# Agents.md — Mixotype DAW 开发指南

> 本文档面向接手开发的 AI agent 与人类开发者，是项目的工作手册：说明项目是什么、怎么构建、有哪些不可逾越的红线、以及开发的固定流程。
> **阅读策略**：会话开始只读本文即可获得项目的准确定位、代码工程结构（§3）、线程模型（§4）与全部红线（§6）；涉及具体修改时再按需深入对应文档（决策表见 §9）——**不要通读全部文档**。
> 文档是工作的权威依据，动手前请先阅读本文，再按修改类型阅读对应文档。

---

## 1. 项目概述

Mixotype 是一个面向 AI 自动混音研究的数字音频工作站（DAW）。产品核心定位："AI 原生"混音工作台——**AI agent 是产品的第一类用户**：通过 TCP 上的 JSON-RPC 接口（端口 9832，9 域 92 方法）像混音师一样实时操作混音、经环形缓冲实时监听混音结果，形成感知—行动闭环；人工在图形界面中与 AI 同台协作细调（**共享撤销栈**，人机互不覆盖，人类保留最终控制权）。

技术栈：**C++17 + JUCE 9 + CMake**，Windows（MSVC / Visual Studio 2026）为主要平台，Linux（WSL2 实测）可构建；应用完全便携（所有持久化文件位于程序目录）。

产品定位的完整论述（痛点/解法/应用价值）见 [ProductIntroduction.md](ProductIntroduction.md)——非开发场景，一般不必读。

### 1.1 持久化文件（应用完全便携）

**所有持久化文件位于程序目录**：

```
<exe目录>/
├── MiSans-Regular.ttf           # UI 字体资源（构建时复制，缺失回退系统字体，见 §6.7）
├── MiSans-Bold.ttf              # UI 字体资源（同上）
├── logo.png                     # 产品图标（构建时复制；UI 绘制用——ChromeWindow 标题栏/欢迎页经 getAppIcon 惰性读取；exe 自身的平台图标来自 ICON_BIG 生成的资源，与此文件无关）
├── plugin-list.xml              # 插件扫描缓存（子进程写入，主进程读取，见 src/PluginHost/AGENTS.md）
├── plugin-scan-deadman.txt      # 扫描崩溃插件黑名单（dead man's pedal）
├── lang/                        # UI 翻译表（构建从 src/Assets/lang/ 拷贝，见 src/Utils/I18n.md）
├── logs/                        # 运行日志（保留最近 5 个）
└── crashes/                     # 崩溃报告 .txt + minidump .dmp
```

仓库根目录另有 `tools/svg2juce.py`（SVG → JUCE Path 转译脚本，图标交付工具；不入构建、无第三方依赖，见 src/UI/UiDesign.md §7）。

## 2. 工作约定（用户已授权）

1. **代码修改、调试、编译、测试可直接执行，无需再次确认**——用户已明确授权。
2. **每次功能增删改后，必须检查全部文档是否需要同步更新**——文档是后续 agent 的权威依据，与实际实现脱节会造成误导。检查范围：docs/ 全局文档（本文、DevelopmentEnvironment.md、ProductIntroduction.md）+ 各源码目录的 `AGENTS.md` 与其配套规范文档（src/UI/UiDesign.md、src/ControlAPI/ControlApi.md、src/App/ProjectFileFormat.md、src/Utils/I18n.md）。重点核对：模块功能清单（各模块 AGENTS.md §5）、线程模型（本文 §4）、已知限制（本文 §7.2）、格式规范。
3. **代码质量红线**——所有代码必须符合软件工程规范：清晰有条理、人类工程师可读可修改；重复出现两次以上的相同逻辑要抽取为函数/辅助类（必要封装与代码复用），但**不要过度设计**——不为可能永远不会出现的需求引入抽象层、模板或框架；命名自解释、注释说明"为什么"而非"是什么"、控制函数长度与耦合（调用关系清晰、依赖方向单一）。写代码前先看相邻代码的风格并保持一致。
4. **UI 控件状态同步**——引擎参数可能通过多种途径变化（控件自身操作、右键菜单、RPC 命令、自动化曲线等）。任何展示引擎状态的控件都必须从引擎状态同步（周期性轮询或事件驱动），**控件状态是引擎状态的投影，不是独立副本**——只响应自身操作而不回读引擎，会在其他途径改变参数时留下过期的控件状态（违反示例：插槽旁通按钮只在自己的 onClick 写引擎而不回读旁路状态，右键菜单 bypass 后按钮图标不更新）。新增/修改控件时检查：引擎状态从别处改变后，该控件是否会更新。
5. **UI 代码必须符合设计规范（强制红线）**——任何涉及 UI 的代码更改（视觉、布局、新控件、颜色、字体、间距）必须以 `src/UI/UiDesign.md`（UI 设计规范，唯一权威）为准则：颜色/字体/间距一律引用 `MixotypeLookAndFeel` token 常量，**禁止在组件中硬编码样式或魔法数值**；新增控件样式先查规范对应章节；与规范不一致的实现必须同步更新规范而不是放任偏离。参考：UI 模块指南见 src/UI/AGENTS.md，token 与绘制方法清单见规范 §9。
6. **git 提交信息规范（红线）**——**始终使用英文撰写提交信息**，且**风格与仓库既有提交保持一致**：遵循既有格式（`feat:`/`fix:`/`docs:`/`chore:` 等类型前缀 + 单行主题，必要时附详情），只描述本次改动的实质内容；**提交信息中不得出现任何 AI agent 协作、共同创作（co-authorship）的信息**：不附加 `Co-Authored-By` 等署名行，不使用 "AI"/"Claude"/"agent" 协作或"共同创作"等措辞（见附录"固定流程"第 2 条）。

## 3. 代码工程结构

> 结构速览——回答"代码在哪、依赖怎么走、核心机制是什么"，是改动前的定位地图。每个模块的完整文件树（每个文件的职责注释）与机制细节见各源码目录的 `AGENTS.md`（§9 决策表）。

### 3.1 目录结构

| 目录 | 职责 | 模块指南 |
|------|------|---------|
| `src/App/` | 应用入口与工程管理：启动状态机、工程目录模式（save/load/new/close/导入/导出） | [src/App/AGENTS.md](../src/App/AGENTS.md) + [ProjectFileFormat.md](../src/App/ProjectFileFormat.md) |
| `src/Audio/` | 音频引擎核心：Engine、图节点（推子/插件/发送）、自动化、延迟回收（线程红线见 §6.1） | [src/Audio/AGENTS.md](../src/Audio/AGENTS.md) |
| `src/PluginHost/` | 插件扫描与实例化：子进程扫描 + XML 缓存 + 黑名单 | [src/PluginHost/AGENTS.md](../src/PluginHost/AGENTS.md) |
| `src/ControlAPI/` | AI 控制层：JSON-RPC 服务器 + 方法注册表分发（接口权威见 ControlApi.md） | [src/ControlAPI/AGENTS.md](../src/ControlAPI/AGENTS.md) + [ControlApi.md](../src/ControlAPI/ControlApi.md) |
| `src/UI/` | 界面组件：按功能域分子目录（Common/Windows/Arrangement/Mixer/TrackList/Browser/Transport；MainContent/MixotypeLookAndFeel/RenameOverlay/UiHelpers/TextRefreshable 在根） | [src/UI/AGENTS.md](../src/UI/AGENTS.md) + [UiDesign.md](../src/UI/UiDesign.md) |
| `src/Utils/` | 通用工具：命令队列、环形缓冲、音频加载、日志、崩溃捕获、I18n（翻译表加载与语言切换） | [src/Utils/AGENTS.md](../src/Utils/AGENTS.md) + [I18n.md](../src/Utils/I18n.md) |
| `src/Assets/` | 自产资源：logo.png（CMake ICON_BIG 生成平台图标 + 运行目录拷贝，见 §6.7）、lang/（UI 翻译表 .juce，构建拷贝到 exe 目录，规范见 I18n.md）、svg_icon/（图标 SVG 源件——轨道类型图标与图钉，转译为 Path 入库 UiHelpers，仅作交付源件，见 UiDesign.md §7.5/§7.5b） | [src/Assets/AGENTS.md](../src/Assets/AGENTS.md) |
| `src/ThirdParty/` | 第三方：JUCE（vendor 进主仓库 git 跟踪，含四处修补，见 DevelopmentEnvironment.md）、字体 | — |
| `plugins/` | 自产音频插件（独立 CMake 工程）：MixoGain 示例与 ProtoEQ 参数均衡器已实现；ProtoComp/ProtoL 预留。构建、格式策略（VST3/AU/Standalone）与插件侧红线见 [../plugins/AGENTS.md](../plugins/AGENTS.md) | [plugins/AGENTS.md](../plugins/AGENTS.md) |
| `tools/` | 开发期工具（不入构建）：svg2juce.py（SVG → JUCE Path 转译脚本，图标交付用，见 UiDesign.md §7） | — |

### 3.2 运行时依赖与数据流

**运行时依赖关系**：

```
MixotypeApplication
├── AudioDeviceManager ──► Engine（注册为音频回调）
├── Engine ──► AudioProcessorGraph
│     ├── TrackProcessor（包装 Track，读 position 原子）
│     └── PluginProcessorNode（包装 Track 持有的插件实例）
├── PluginScanner（子进程扫描 → plugin-list.xml）
├── PluginFactory（按缓存实例化插件）
├── ProjectManager（save/load/export，读 Engine 状态）
├── CommandDispatcher（RPC 命令 → Engine/PluginFactory/ProjectManager/AudioMonitor）
├── JsonRpcServer（TCP 9832 → CommandDispatcher）
└── AudioMonitor（Engine 音频回调写入 → 环形缓冲）
```

**数据流**：

```
AI agent ──JSON-RPC──► JsonRpcServer ──► CommandDispatcher
                                          ├─ 读/写 Engine（engineLock 串行）
                                          ├─ 自动化写 → AudioCommandQueue（lock-free）
                                          └─ 工程操作 → ProjectManager
音频设备 ◄──AudioDeviceManager──► Engine::audioDeviceIOCallbackWithContext
              └─ 每 block：drain 命令队列 → updateAutomation（仅播放）→ graph.processBlock
                 → 电平表计量；播放时 → 输出到设备 + 写入 AudioMonitor 环形缓冲
                 （停止时图仍处理以保持电平表实时——片段与设备输出静音，见 src/Audio/AGENTS.md §3.5）
```

### 3.3 核心机制速览（细节见各模块指南）

| 机制 | 一句话要点 | 模块指南 |
|------|-----------|---------|
| 图构建与拓扑更新 | 两遍构建（TrackProcessor → 插件链 → 发送分支（pre-fader）→ TrackBaseNode → 输出目标）；**一切图变更经消息线程 `runTopologyUpdate`**；轨道指针 + 自动化目标快照随渲染序列原子发布 | src/Audio/AGENTS.md §3.1 |
| 延迟回收（graveyard） | 被音频线程引用的对象（轨道/快照/Clip 列表/插件实例 + 旁路标志/发送原子）换出后**一律延迟销毁**，block 计数 +2 后由消息线程 timer 统一销毁 | src/Audio/AGENTS.md §3.2 |
| Clip 模型 | 不可变 ClipList 快照 + 原子 exchange；音频数据在控制线程载入；音频线程只读 | src/Audio/AGENTS.md §3.3 |
| 插件链 | 实例由 Track 持有，图内 `PluginProcessorNode` 包装；旁路为堆分配原子（随实例延迟回收）；**实例创建必须在消息线程**（`PluginFactory::createPlugin` 内部处理线程跳转与超时防御） | src/Audio/AGENTS.md §3.4 + src/PluginHost/AGENTS.md §3.2 |
| 自动化 | 写路径：RPC/UI → `AudioCommandQueue` → 音频线程 drain 改 map（**音频线程是唯一写者**，控制线程持 SpinLock 拷贝读）；应用：每 block 插值写轨道原子/插件参数/发送原子（经快照）；链结构变更自动清理孤儿曲线 | src/Audio/AGENTS.md §3.5 |
| 命令队列 | MPSC：生产者小锁串行 append（消费者永不等锁）、音频线程免锁消费；满丢弃记日志（容量 256） | src/Utils/AGENTS.md §3.1 |
| 插件扫描 | 子进程 + SEH 保护 + XML 缓存 + 黑名单（dead man's pedal）；启动总是扫描：有缓存为**增量扫描**（mtime 未变跳过，数秒）、无缓存为首启全量（~220s）；开屏页等待扫描完成（5 分钟超时防御），默认路径含程序目录 `plugins/`（自产插件，不可移除） | src/PluginHost/AGENTS.md §3.1 |
| RPC 层 | 方法注册表分发：查找 → 契约校验（-32602）→ 执行 → 错误信封；同步修改自动进共享撤销栈，异步 automation 除外 | src/ControlAPI/AGENTS.md §3.1 |
| 音频监听 | SPSC 环形缓冲（1 秒交错 float32）；进程内（跨进程共享内存未实现，`audio.readBuffer` 为 △ 预留） | src/ControlAPI/AGENTS.md §3.2 |
| 离线渲染 | `rendering` 标志隔离设备回调；渲染线程自驱 updateAutomation（自动化生效）；要求传输停止 | src/Audio/AGENTS.md §3.6 |
| 工程文件 | ValueTree→XML（.mxp）；加载两遍：全部轨道 → 插件/片段/自动化；**片段为骨架、音频后台并行加载**；要求传输停止 | src/App/AGENTS.md §3.2/§3.3 |
| 日志与崩溃 | `MIXO_LOG` 写 `<exe>/logs/`（仅消息/控制线程调用）；CrashHandler 纯 Win32 静态安装（最早时机），写 `crashes/` 符号栈 + .dmp | src/Utils/AGENTS.md §3.2 |

## 4. 线程模型

> 三类线程的职责边界与共享数据保护方式，是全部并发代码的基石，**改动前必读**。这是**全局权威总表**；各模块的专属约束见对应 AGENTS.md。

### 4.1 三类线程

| 线程 | 职责 | 禁止 |
|------|------|------|
| **音频线程** | 设备回调：drain 队列、应用自动化、graph.processBlock、写监听 | **禁锁、禁分配、禁 I/O**（唯一例外见 src/Audio/AGENTS.md §3.5） |
| **消息线程** | UI、JUCE timer、graph 拓扑更新、插件编辑器 | 无特别限制，但不得阻塞过久 |
| **RPC 线程**（每客户端） | JSON-RPC 处理（全程持 commandLock 串行） | 不得直接改 graph 拓扑（见 src/Audio/AGENTS.md §3.1） |

### 4.2 共享数据保护方式总表

| 数据 | 保护方式 | 读写方 |
|------|---------|--------|
| volume/pan/mute/solo（Track） | `std::atomic` | 任意线程 |
| masterVolume / position / bpm / playing | `std::atomic` | 任意线程 |
| `Engine::tracks` 向量 | `engineLock`（CriticalSection） | 控制线程（UI+RPC），音频线程**不碰** |
| 轨道指针快照 `audioTrackArray` | 原子指针交换 + 延迟回收 | 控制线程写，音频线程只读 |
| 插件链向量（Track） | `controlLock` | 控制线程；音频线程经图节点间接访问实例 |
| 插件实例 | Track 持有；图经 `PluginProcessorNode` 引用 | 控制线程管理生命周期，音频线程经节点调用 |
| Clip 列表 | 不可变快照 + 原子指针交换 + 延迟回收 | 控制线程写，音频线程只读 |
| 自动化 curves map | `juce::SpinLock`；**音频线程是唯一写者** | 写：音频线程（drain 时）；读：音频线程（免锁）+ RPC（持锁拷贝） |
| 命令队列 | SPSC ring（生产者互斥串行，消费者免锁） | 生产者=RPC/UI，消费者=音频线程 |
| 名称/颜色/片段（Track 控制侧） | `controlLock` | 控制线程 |
| `ProjectManager::currentFile` | `currentFileLock`（CriticalSection） | 写=RPC 线程（project.load/save/new/close），读=消息线程（30Hz 片段扫描经 `resolveProjectFile`/文件夹 getter） |
| `ProjectManager::pendingPlugins`（插件骨架队列） | `pendingPluginsLock`（CriticalSection） | 写=applyProjectTree（UI 消息线程或 RPC 线程 project.load），读=消息线程 30Hz 扫描（`processNextPendingPlugin` 持锁取队首） |
| `ProjectManager::importQueue` | `importQueueLock`（CriticalSection） | 写=消息线程 30Hz 扫描，读=4 个导入 worker |
| AudioMonitor 环形缓冲 | SPSC 原子指针 | 写=音频线程，读=AI 进程线程 |

### 4.3 锁顺序（防死锁）

- 统一顺序：`commandLock → engineLock → controlLock`
- **禁止**在持有 engineLock 时等待消息线程（互等会死锁，见 src/Audio/AGENTS.md §3.1）
- 音频线程从不持任何互斥锁（SpinLock try-lock 除外）

## 5. 构建

CMake 未加入系统 PATH，需用完整路径调用：

```powershell
$cmake = "D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

# 配置（首次或 CMakeLists.txt 变更后）
& $cmake -B build -G "Visual Studio 18 2026" -A x64

# Debug / Release 构建
& $cmake --build build --config Debug
& $cmake --build build --config Release
```

构建产物：`build/Mixotype_artefacts/Debug/Mixotype.exe`（Mixotype 目标已启用 MSVC `/MP` 并行编译——MSBuild 在单个工程内默认串行编译，勿移除该选项，详见 DevelopmentEnvironment.md §2）

**Linux（实测验证于 WSL2 Ubuntu 22.04，GCC 11.4）**：依赖 `build-essential cmake ninja-build pkg-config libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxrender-dev libxi-dev libfreetype6-dev libfontconfig1-dev libcurl4-openssl-dev`（缺一个会在配置/编译期报对应头缺失，如 `ft2build.h`=freetype、`XInput2.h`=libxi）。构建目录建议放 ext4 文件系统（WSL 内）而非 `/mnt/` 挂载盘（9p I/O 慢）：

```bash
cmake -S <源码目录> -B ~/mixotype-build-linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build ~/mixotype-build-linux
```

产物：`~/mixotype-build-linux/Mixotype_artefacts/Debug/Mixotype`（ELF，字体/logo 由 POST_BUILD 拷到同目录；WSLg 下 GUI 可直接显示）。

**macOS（实测验证于 Apple Silicon，macOS 15.5 + Xcode CLT AppleClang 17 + CMake 4.4）**：无需额外依赖（CoreAudio/ Cocoa 框架随 SDK 提供；JUCE 模块不需手动装 freetype/ X11）。首次配置前须确认 `src/ThirdParty/JUCE/extras/Build/` 存在（历史上被根 `.gitignore` 的 `build/` 误忽略，见 DevelopmentEnvironment.md §7）：

```bash
cmake -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j $(sysctl -n hw.ncpu)
```

产物：`build/Mixotype_artefacts/Debug/Mixotype.app`（app bundle，字体/logo/lang 由 POST_BUILD 拷到 `Contents/MacOS/`；RPC 端口 9832 与 Windows 一致）。macOS 上 JUCE 调试断言直接打到 stderr（MSVC 下只进调试器输出窗口），冒烟时应留意 stderr 噪音。

完整工具链信息（VS 版本/CMake 参数/JUCE 模块/编译定义/已知环境问题）见 [DevelopmentEnvironment.md](DevelopmentEnvironment.md)。

## 6. 核心约束（红线）

以下约束**违反可能导致爆音、崩溃或死锁**。完整原理见各模块指南（§9 决策表）。

### 6.1 实时音频线程红线

- **禁止**在音频线程中使用 mutex/lock
- **禁止**在音频线程中分配内存（new/malloc/vector resize）
- **禁止**在音频线程中执行 I/O（文件/网络/打印）
- 跨线程通信使用 `std::atomic` 或 lock-free 队列
- UI 与引擎通信使用 JUCE `MessageManager::callAsync`
- 唯一有界例外：命令 drain 中自动化 map 的稀有插入（src/Audio/AGENTS.md §3.5）

### 6.2 延迟回收（graveyard）模式——最重要的模式

被音频线程引用的对象（片段列表、轨道快照、插件实例、旁路标志、发送原子）被控制线程换出/移除后，**一律延迟销毁，绝不立即 delete**——即使它就是控制侧当前副本。立即 delete 会在音频线程处理中途造成 use-after-free 崩溃。判定与销毁细节见 src/Audio/AGENTS.md §3.2。

### 6.3 graph 拓扑更新

所有 graph 变更必须经 `Engine::runTopologyUpdate`（消息线程执行），**不得在持有 engineLock 时等待消息线程**。见 src/Audio/AGENTS.md §3.1。

### 6.4 UI 样式红线

- 颜色/字体/间距/圆角/布局尺寸一律引用 `MixotypeLookAndFeel` token（**禁止硬编码样式/魔法数值**）；主题换肤只改 `accentColour` 一处。见 src/UI/UiDesign.md §9.1/§9.4
- **控件状态是引擎状态的投影**（§2 约定 4）——其他途径（右键菜单/RPC/自动化）改变参数后控件必须能更新（轮询或事件驱动），不得只回写不回读

### 6.5 界面国际化（i18n）

所有用户可见字符串经 `juce::translate()` 接入，翻译表为 `<exe>/lang/*.juce`（构建从 `src/Assets/lang/` 拷贝，缺失回退英文，与字体同款惰性加载）；语言切换立即生效（`TextRefreshable` 走查刷新）；RPC 错误消息与日志保持英文。**改 UI 字符串必须同步翻译表**，规范见 [src/Utils/I18n.md](../src/Utils/I18n.md)。

### 6.6 源码与 CMake 约定

- 新增 `.cpp` 文件必须添加到 `CMakeLists.txt` 的 `target_sources()`
- `project()` 必须声明 `LANGUAGES C CXX`（JUCE 要求 C 编译器）
- 每个 JUCE 目标必须调用 `juce_generate_juce_header()`
- 头文件一律 `#pragma once`；类加 `JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR`
- 项目内头文件使用相对路径：`#include "../Audio/Engine.h"`
- **Mixotype 目标已启用 MSVC `/utf-8`**（CMakeLists.txt）：源码可安全使用 UTF-8 中文注释；移除该选项会导致中文注释被按系统代码页解读而解析失败（C2447）
- **Mixotype 目标已启用 MSVC `/MP` 并行编译**（CMakeLists.txt，勿移除）：MSBuild 在单个工程内默认串行调用 cl.exe，`/MP` 按逻辑核心数并行编译（全量重建与头文件重编译实测均约快 2.6 倍，原因与数据见 DevelopmentEnvironment.md §2）；与预编译头 `/Yc` 互斥
- 目录职责与新增文件摆放见各模块 AGENTS.md §2（UI 按功能域分子目录：`Common/` 公用控件、`Windows/` 独立窗体、`Arrangement/` 编排视图、`Mixer/` 混音台、`TrackList/` 轨道列表、`Browser/` 插件浏览器、`Transport/` 走带栏；`MainContent`/`MixotypeLookAndFeel`/`RenameOverlay`/`UiHelpers` 在根）

### 6.7 字体与产品图标（运行目录资源文件，不嵌入 exe）

全 UI 使用 **MiSans**（免费商用，授权见 `src/ThirdParty/Fonts/MiSans-LICENSE.txt`），数字等宽。构建时 CMake `POST_BUILD` 复制两个 TTF 与 `src/Assets/logo.png` 到 exe 目录（发布时须与 exe 同目录），运行时 `getUiTypeface` 从 exe 目录惰性读取、**缺失回退系统字体**并记日志；`getAppIcon` 同模式读取 `logo.png`（缺失跳过绘制并记日志）；**UI 绘制一律用预缩放缓存变体 `getAppIcon(size)`**（渐进式减半 + bicubic 收尾、按尺寸缓存、1:1 blit 防锯齿，见 src/UI/UiDesign.md §7.4），勿用原图直绘。**exe 自身平台图标（任务栏/原生标题栏/资源管理器）由 CMake `juce_add_gui_app` 的 `ICON_BIG` 在配置期从同一 PNG 生成**（Windows `icon.ico` 嵌入 exe、macOS `.icns`），勿删 `ICON_BIG` 参数与 `src/Assets/logo.png`。**勿删除字体文件、logo.png、构建复制命令或 `juce_generate_juce_header`**（JuceHeader.h 的 BinaryData include 是条件性的，移除 `juce_add_binary_data` 后自动消失）。规格见 src/UI/UiDesign.md §3.1/§7.4/§8.7。

### 6.8 JUCE 9 API 差异

JUCE 9 移除了若干旧 API（无 `GainProcessor`/`setBypassed`/`prepare()`/`deleteThisWindow`/`Component::onMouseDown`；`addDefaultFormats()` 已删除——用 `addDefaultFormatsToManager`；`getMenuForIndex` 带菜单名参数；`AudioFormatWriter::write` 是 int 版（float 用 `writeFromFloatArrays`）；`Array::sort` 不收 lambda），完整清单见 [DevelopmentEnvironment.md](DevelopmentEnvironment.md) §5；**写码前先 grep 本地 JUCE 头确认签名**（`src/ThirdParty/JUCE/`）。**`File::createOutputStream()` 打开即追加**（`OPEN_ALWAYS` + 指针移到文件尾，不截断）——覆盖写文件（缓存重写/导出/渲染）前必须先 `deleteFile()`；原子覆盖用 `replaceWithText`/`replaceWithData`（临时文件+改名），追加用 `appendText`。

### 6.9 插件实例生命周期

- 实例**创建必须发生在消息线程**（JUCE VST3 硬性要求）；`PluginFactory::createPlugin` 内部处理线程跳转与超时防御，调用方直接调用即可
- 实例销毁在控制线程；被图引用的实例/旁路标志必须**延迟回收**（§6.2）
- 细节见 src/Audio/AGENTS.md §3.4 与 src/PluginHost/AGENTS.md §3.2

### 6.10 新共享数据保护

新共享数据：要么**原子交换+延迟回收**（不可变快照），要么**文档化的锁**；音频线程侧必须免锁。UI 组件通过 `trackId` + `engine.getTrack()` 访问轨道（禁止持有跨生命周期的 `Track&`）。

### 6.11 日志与程序目录

- 日志用 `MIXO_LOG`（仅消息/控制线程调用）；崩溃机制勿动（`Main.cpp` 的静态安装顺序）
- 扫描缓存/黑名单/日志/崩溃目录固定在程序目录（`getAppDirectory` 模式），勿改回用户目录

### 6.12 git 提交（红线）

**英文**提交信息、风格与既有提交一致（`feat:`/`fix:`/`docs:`/`chore:` 前缀 + 单行主题）；**禁止任何 AI 协作署名**（无 `Co-Authored-By`，不提 AI/agent 协作措辞）——见 §2 约定 6。

## 7. 开发状态

改动前先查对应模块指南。

### 7.1 已实现概览（细节见各模块指南）

| 功能域 | 模块指南 |
|--------|---------|
| 音频引擎（多轨混音/片段播放/自动化/路由/导出/删除闭环） | [src/Audio/AGENTS.md](../src/Audio/AGENTS.md) §5 |
| 插件宿主（扫描/加载/旁路/链内排序/延迟补偿/延迟实例化） | [src/PluginHost/AGENTS.md](../src/PluginHost/AGENTS.md) §5 |
| Control API（JSON-RPC 9 域 92 方法/契约校验/共享撤销栈） | [src/ControlAPI/AGENTS.md](../src/ControlAPI/AGENTS.md) §5 + [ControlApi.md](../src/ControlAPI/ControlApi.md) |
| 工程管理（工程目录模式/.mxp v1.2/撤销重做/导入导出/视图状态） | [src/App/AGENTS.md](../src/App/AGENTS.md) §5 + [ProjectFileFormat.md](../src/App/ProjectFileFormat.md) |
| UI（编排视图/混音台/轨道列表/浏览器/走带栏/工具栏/窗体家族/国际化） | [src/UI/AGENTS.md](../src/UI/AGENTS.md) §4 + [UiDesign.md](../src/UI/UiDesign.md) |
| 自产插件（MixoGain 示例、ProtoEQ 参数均衡器；ProtoComp/ProtoL 预留） | [plugins/AGENTS.md](../plugins/AGENTS.md) |

### 7.2 尚未实现与已知限制

**尚未实现**：录音、自动化曲线形状（贝塞尔等插值模式，现仅直折线）、共享内存跨进程监听、MIDI 录制/合成。

| 限制 | 说明 | 建议方向 |
|------|------|---------|
| 共享内存跨进程监听 | 完整形态未实现，当前为进程内环形缓冲 | 按规格实现 `Utils/SharedMemory`（Windows 命名共享内存 + 双缓冲头） |
| 自动化曲线形状 | 无贝塞尔/平直段（现仅直折线；音量曲线已为 dB 感知插值，其余参数线性插值，见 src/Audio/AGENTS.md §3.5） | 曲线点增加插值模式字段 |
| 录音 | 无输入录制 | Transport 增加 record 状态 + 录制 Clip |
| 撤销粒度 | 整工程快照（撤销/重做复用内存中片段音频与插件实例，仅快照新增项重新加载/实例化） | 命令式增量撤销 |
| 命令 drain 稀有分配 | 自动化 map 插入在音频线程 | 预分配曲线槽位或控制线程预构建节点 |
| 工程全量音频就绪耗时 | 打开即响应（骨架 clip），但全部 clip 音频在后台 4 worker 并行加载，多轨大工程全就绪需数秒至数十秒（Debug 构建更慢）；未就绪片段播放为静音 | AI 工作流经 `project.getLoadStatus` 轮询等待 `fullyLoaded` 后再开始；如需内存有界可演进为淘汰策略 |
| 插件实例化阻塞消息线程 | VST3 创建必须在消息线程（JUCE 硬性约束），工程打开采用延迟实例化后单个重型插件创建期间（数秒级）UI 仍短暂无响应 | 进程外插件托管（子进程隔离 + 加载不卡主进程）为远期方向 |
| 扫描子进程耗时（首启） | 首次全量扫描实测约 220s（~470 插件，含 WaveShell 等大包）；**之后启动为增量扫描**（子进程加载缓存，mtime 未变的插件跳过，实测 3s 级）；开屏页等待期间有超时防御（5 分钟） | 进度回调到 UI；跳过可忽略插件 |
| SRC 质量 | 导入/导出用 4 点 Lagrange（速度快、控制线程不卡 UI） | 可升级 WindowedSinc（慢 20-50 倍，需后台线程转换）或引入 libsamplerate |
| 输出端无峰值保护 | 无 true-peak 检测与输出限制器：float32 渲染/监听可超 0dBFS（float 不截断，超载不预警）；导出转 16/24-bit 时 JUCE 抖动只处理量化、不做限幅，超 0dBFS 被截断产生破音 | 输出链加 true-peak 仪表与/或限制器；导出前限幅 |
| MIDI 轨道 | 类型存在但无 MIDI 录制/合成 | 接入 Synthesiser + MIDI 文件 |
| 图总延迟不用于对齐 | 输出-only 图：并行路径在内部已对齐，但整条混音相对播放头均匀晚最长路径延迟（含插件延迟），自动化相对可闻音频有同等偏移（<50ms 量级）——无输入信号故无需输入延迟补偿 | 如需消除可闻偏移，可在输出缓冲后做总延迟补偿（在设备回调末尾延迟 totalLatency 后再写输出，配合播放头补偿） |

## 8. 调试

- 崩溃报告与日志在**程序目录**（`build/Mixotype_artefacts/Debug/` 下的 `crashes/`、`logs/`），不在用户目录
- 崩溃分析流程：读 `crashes/mixotype-*.txt` 的符号化调用栈定位 → 必要时用 `.dmp` 深挖
- JSON-RPC 冒烟测试：连 `127.0.0.1:9832`，逐行发送 `{"jsonrpc":"2.0","id":N,"method":"...","params":{}}`（注意：大响应是多行 JSON，需按括号平衡读取）

## 9. 文档导航（按需阅读决策表）

文档按**源码模块**分置：docs/ 只放全局文档（本工作手册、开发环境、产品介绍、HTML 原型）；每个源码目录内放该模块的 `AGENTS.md` 与其配套规范文档。互相引用，**各模块 AGENTS.md 是模块代码的权威说明**。**阅读策略：会话开始只读本文（Agents.md）；按下面改动类型按需深入对应文档，不要通读全部文档**：

| 改动类型 | 必读 | 说明 |
|---------|------|------|
| 任何改动 | 本文（docs/Agents.md） | 定位、结构（§3）、线程模型（§4）、红线（§6）、流程（附录） |
| 改 UI 视觉/布局/控件/颜色/字体 | `src/UI/UiDesign.md` | UI 设计规范（唯一权威）：token 与绘制方法清单见 §9，设计意图溯源见 §10。样式一律走 `MixotypeLookAndFeel` token，禁止硬编码（§2 约定 5） |
| 改 UI 代码（非视觉） | `src/UI/AGENTS.md` | UI 模块结构、状态投影红线、开发状态 |
| 改 UI 字符串/新增语言 | `src/Utils/I18n.md` | 界面国际化规范（唯一权威）：字符串一律包 `juce::translate()`、长驻组件实现 `TextRefreshable`、改字符串必须同步 `src/Assets/lang/zh-CN.juce`、新增语言流程 |
| 新增/修改 RPC 方法 | `src/ControlAPI/ControlApi.md` | 接口设计与使用手册：接口增改**先在此定案契约再实现**（§6 参数表 + §9 三步流程）；实现架构见 src/ControlAPI/AGENTS.md |
| 工程保存/加载/导出/撤销 | `src/App/ProjectFileFormat.md` | `.mxp` 工程文件格式规范 v1.2；工程侧机制见 src/App/AGENTS.md |
| 引擎/图/延迟回收/自动化/片段 | `src/Audio/AGENTS.md` | 引擎机制权威（图构建 §3.1、延迟回收 §3.2、Clip 模型 §3.3、插件链 §3.4、自动化 §3.5、导出 §3.6、传输 §3.7） |
| 插件扫描/实例化 | `src/PluginHost/AGENTS.md` | 扫描子进程/缓存/黑名单/实例化线程规则 |
| 自产插件开发（plugins/） | `plugins/AGENTS.md` | 插件工程构建/格式策略（VST3/AU/Standalone）/插件侧红线；目录规划见各插件 README |
| 应用入口/工程管理 | `src/App/AGENTS.md` | 启动序列/工程生命周期/加载/视图状态/缓存/采样率模型 |
| 通用工具/队列/日志/崩溃 | `src/Utils/AGENTS.md` | 命令队列/环形缓冲/音频加载/日志/崩溃捕获 |
| 资源文件（logo/lang/svg_icon） | `src/Assets/AGENTS.md` | 自产资源维护规则 |
| 开发环境/工具链/环境问题 | `docs/DevelopmentEnvironment.md` | 工具链、CMake、JUCE 模块、编译定义、已知环境问题与修补 |
| 理解产品定位（对外介绍/新人上手） | `docs/ProductIntroduction.md` | 产品"是什么、为谁解决什么问题"；非开发场景 |
| 预览布局与 Resize 行为 | `docs/prototypes/` | HTML 原型（`main-interface.html` / `audio-settings.html`，浏览器打开）；仅供追溯 |

> 规则：**动手前必读**对应文档——改 UI 前读 UiDesign.md、改 RPC 前读 ControlApi.md、动引擎/图/线程前读 src/Audio/AGENTS.md 相关章节；文档与实际实现脱节时，以代码为准并同步修正文档（§2 约定 2）。

---

## 附录：开发流程与验证

### 固定流程

1. **每次改动后构建验证** — 执行 `cmake --build build --config Debug`，确认无错误
2. **确认修改无误后立即询问用户是否提交 git 更改，征得同意后就提交** — 每次确认代码修改无误（构建通过、功能验证完成）后立即询问提交，不积压；提交信息说明改动内容
3. **新增文件必须更新 CMakeLists.txt** — 添加到 `target_sources()`
4. **适度修改已有文件的接口** — 只扩展会导致代码堆积、逻辑混乱。必须修改旧代码时，保证已有功能不受影响

### 验证检查清单

每次改动后确认：

- [ ] `cmake --build build --config Debug` 成功
- [ ] 新增文件已添加到 `CMakeLists.txt`
- [ ] 头文件包含 `#pragma once`
- [ ] 类包含 `JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR`
- [ ] 无编译警告（C4819 编码警告可忽略）
- [ ] 功能/文档/架构相关改动已同步全部文档（docs/ 全局文档 + 各模块 AGENTS.md/规范文档）

### 冒烟与回归

```bash
# 1. 构建
& $cmake --build build --config Debug

# 2. 冒烟：窗口出现、端口 9832 监听、日志写入 <exe>/logs/
./build/Mixotype_artefacts/Debug/Mixotype.exe

# 3. JSON-RPC 冒烟（逐行发送 JSON，大响应按括号平衡读取，见 src/ControlAPI/ControlApi.md §4.3）
# 4. 崩溃回归：检查 <exe>/crashes/ 无新增
```

已有自动化验证覆盖：轨道/片段/自动化/传输/保存/加载/导出 WAV 往返、真实 VST3 加载与参数读写、4 轮压力测试稳定性。改动涉及音频引擎/图/线程模型时，建议重复 src/Audio/AGENTS.md §3.2–§3.6 涉及路径的压力测试。

### 已知问题

- **C4819 编码警告**：JUCE 源码中的 harfbuzz 库含非 ASCII 字符产生此警告，可忽略。
- **JuceHeader.h 未生成**：若编译报错 `无法打开包括文件: "JuceHeader.h"`，检查 CMakeLists.txt 是否调用了 `juce_generate_juce_header()`。
- **CMake 4.x 与 JUCE 版本文件不兼容、JUCE 内存字体注册表单例退出崩溃、Win32 非客户区点击焦点丢失、Linux SIMD int64 编译失败**：见 [DevelopmentEnvironment.md](DevelopmentEnvironment.md) §7 的修补记录（升级 JUCE 后需重新应用）。
