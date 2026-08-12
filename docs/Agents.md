# Agents.md — Mixotype DAW 开发指南

> 本文档面向接手开发的 AI agent 与人类开发者，是项目的工作手册：说明项目是什么、怎么构建、有哪些不可逾越的红线、以及开发的固定流程。
> **阅读策略**：会话开始只读本文即可获得项目的准确定位、代码工程结构（§3）、线程模型（§4）与全部红线（§6）；涉及具体修改时再按需深入 docs/ 对应文档（决策表见 §9）——**不要通读全部文档**。
> 文档是工作的权威依据，动手前请先阅读本文，再按修改类型阅读对应文档。

---

## 1. 项目概述

Mixotype 是一个面向 AI 自动混音研究的数字音频工作站（DAW）。产品核心定位："AI 原生"混音工作台——**AI agent 是产品的第一类用户**：通过 TCP 上的 JSON-RPC 接口（端口 9832，9 域 79 方法）像混音师一样实时操作混音、经环形缓冲实时监听混音结果，形成感知—行动闭环；人工在图形界面中与 AI 同台协作细调（**共享撤销栈**，人机互不覆盖，人类保留最终控制权）。

技术栈：**C++17 + JUCE 9 + CMake**，Windows（MSVC / Visual Studio 2026）为主要平台，应用完全便携（所有持久化文件位于程序目录）。

产品定位的完整论述（痛点/解法/应用价值）见 [ProductIntroduction.md](ProductIntroduction.md)——非开发场景，一般不必读。

## 2. 工作约定（用户已授权）

1. **代码修改、调试、编译、测试可直接执行，无需再次确认**——用户已明确授权。
2. **每次功能增删改后，必须检查 `docs/` 下全部文档（含本文档 `Agents.md` 自身）是否需要同步更新**——文档是后续 agent 的权威依据，与实际实现脱节会造成误导。重点核对：架构文档（功能清单、线程模型、已知限制）、工程格式规范、本文件（开发状态、规则；§3 结构速览引用架构文档 §2，细节以架构文档为准）。
3. **代码质量红线**——所有代码必须符合软件工程规范：清晰有条理、人类工程师可读可修改；重复出现两次以上的相同逻辑要抽取为函数/辅助类（必要封装与代码复用），但**不要过度设计**——不为可能永远不会出现的需求引入抽象层、模板或框架；命名自解释、注释说明"为什么"而非"是什么"、控制函数长度与耦合（调用关系清晰、依赖方向单一）。写代码前先看相邻代码的风格并保持一致。
4. **UI 控件状态同步**——引擎参数可能通过多种途径变化（控件自身操作、右键菜单、RPC 命令、自动化曲线等）。任何展示引擎状态的控件都必须从引擎状态同步（周期性轮询或事件驱动），**控件状态是引擎状态的投影，不是独立副本**——只响应自身操作而不回读引擎，会在其他途径改变参数时留下过期的控件状态（违反示例：插槽旁通按钮只在自己的 onClick 写引擎而不回读旁路状态，右键菜单 bypass 后按钮图标不更新）。新增/修改控件时检查：引擎状态从别处改变后，该控件是否会更新。
5. **UI 代码必须符合设计规范（强制红线）**——任何涉及 UI 的代码更改（视觉、布局、新控件、颜色、字体、间距）必须以 `UiDesign.md`（UI 设计规范，唯一权威）为准则：颜色/字体/间距一律引用 `MixotypeLookAndFeel` token 常量，**禁止在组件中硬编码样式或魔法数值**；新增控件样式先查规范对应章节；与规范不一致的实现必须同步更新规范而不是放任偏离。参考：UI 开发状态见本文件 §7，token 与绘制方法清单见规范 §9。
6. **git 提交信息规范（红线）**——**始终使用英文撰写提交信息**，且**风格与仓库既有提交保持一致**：遵循既有格式（`feat:`/`fix:`/`docs:`/`chore:` 等类型前缀 + 单行主题，必要时附详情），只描述本次改动的实质内容；**提交信息中不得出现任何 AI agent 协作、共同创作（co-authorship）的信息**：不附加 `Co-Authored-By` 等署名行，不使用 "AI"/"Claude"/"agent" 协作或"共同创作"等措辞（见附录"固定流程"第 2 条）。

## 3. 代码工程结构

> 结构速览——回答"代码在哪、依赖怎么走、核心机制是什么"，是改动前的定位地图。完整目录树（每个文件的职责注释）与依赖/数据流图见 [Architecture.md](Architecture.md) §2。

### 3.1 目录结构

| 目录 | 职责 |
|------|------|
| `src/App/` | 应用入口与工程管理：启动状态机、工程目录模式（save/load/new/close/导入/导出） |
| `src/Audio/` | 音频引擎核心：Engine、图节点（推子/插件/发送）、自动化、延迟回收（线程红线见 §6.1） |
| `src/PluginHost/` | 插件扫描与实例化：子进程扫描 + XML 缓存 + 黑名单 |
| `src/ControlAPI/` | AI 控制层：JSON-RPC 服务器 + 方法注册表分发（接口权威见 ControlApi.md） |
| `src/UI/` | 界面组件：按功能域分子目录（Common/Windows/Arrangement/Mixer/TrackList/Browser/Transport；MainContent/MixotypeLookAndFeel/RenameOverlay/UiHelpers 在根） |
| `src/Utils/` | 通用工具：命令队列、环形缓冲、音频加载、日志、崩溃捕获 |
| `src/Assets/` | 自产资源：logo.png（CMake ICON_BIG 生成平台图标 + 运行目录拷贝，见 §6.4） |

### 3.2 运行时依赖与数据流

运行时依赖图与数据流图见 [Architecture.md](Architecture.md) §2.2/§2.3。核心路径：RPC/UI 命令 → `CommandDispatcher` → Engine（engineLock 串行）；音频设备回调每 block 排空命令队列 → 应用自动化 → 图处理 → 输出到设备 + 写入监听环形缓冲。

### 3.3 核心机制速览（细节见架构文档 §4 对应小节）

| 机制 | 一句话要点 | 架构文档 |
|------|-----------|---------|
| 图构建与拓扑更新 | 两遍构建（TrackProcessor → 插件链 → 发送分支（pre-fader）→ TrackGainNode → 输出目标）；**一切图变更经消息线程 `runTopologyUpdate`**；轨道指针 + 自动化目标快照随渲染序列原子发布 | §4.1 |
| 延迟回收（graveyard） | 被音频线程引用的对象（轨道/快照/Clip 列表/插件实例 + 旁路标志/发送原子）换出后**一律延迟销毁**，block 计数 +2 后由消息线程 timer 统一销毁 | §4.2 |
| Clip 模型 | 不可变 ClipList 快照 + 原子 exchange；音频数据在控制线程载入；音频线程只读 | §4.3 |
| 插件链 | 实例由 Track 持有，图内 `PluginProcessorNode` 包装；旁路为堆分配原子（随实例延迟回收）；**实例创建必须在消息线程**（`PluginFactory::createPlugin` 内部处理线程跳转与超时防御） | §4.4 |
| 自动化 | 写路径：RPC/UI → `AudioCommandQueue` → 音频线程 drain 改 map（**音频线程是唯一写者**，控制线程持 SpinLock 拷贝读）；应用：每 block 插值写轨道原子/插件参数/发送原子（经快照）；链结构变更自动清理孤儿曲线 | §4.5 |
| 命令队列 | MPSC：生产者小锁串行 append（消费者永不等锁）、音频线程免锁消费；满丢弃记日志（容量 256） | §4.6 |
| 插件扫描 | 子进程 + SEH 保护 + XML 缓存 + 黑名单（dead man's pedal）；有缓存立即进主界面，无缓存开屏页等待（5 分钟超时防御） | §4.7 |
| RPC 层 | 方法注册表分发：查找 → 契约校验（-32602）→ 执行 → 错误信封；同步修改自动进共享撤销栈，异步 automation 除外 | §4.8 |
| 音频监听 | SPSC 环形缓冲（1 秒交错 float32）；进程内（跨进程共享内存未实现，`audio.readBuffer` 为 △ 预留） | §4.9 |
| 离线渲染 | `rendering` 标志隔离设备回调；渲染线程自驱 updateAutomation（自动化生效）；要求传输停止 | §4.10 |
| 工程文件 | ValueTree→XML（.mxp）；加载两遍：全部轨道 → 插件/片段/自动化；**片段为骨架、音频后台并行加载**；要求传输停止 | §4.11 |
| 日志与崩溃 | `MIXO_LOG` 写 `<exe>/logs/`（仅消息/控制线程调用）；CrashHandler 纯 Win32 静态安装（最早时机），写 `crashes/` 符号栈 + .dmp | §4.12 |

## 4. 线程模型

> 三类线程的职责边界与共享数据保护方式，是全部并发代码的基石，**改动前必读**。详情见架构文档 §3。

### 4.1 三类线程

| 线程 | 职责 | 禁止 |
|------|------|------|
| **音频线程** | 设备回调：drain 队列、应用自动化、graph.processBlock、写监听 | **禁锁、禁分配、禁 I/O**（唯一例外见架构文档 §4.5） |
| **消息线程** | UI、JUCE timer、graph 拓扑更新、插件编辑器 | 不得阻塞过久 |
| **RPC 线程**（每客户端） | JSON-RPC 处理（全程持 commandLock 串行） | 不得直接改 graph 拓扑 |

### 4.2 共享数据保护方式总表

> 完整总表见 [Architecture.md](Architecture.md) §3.2。核心模式：**音频线程只读不可变快照**（轨道指针 `audioTrackArray`、Clip 列表——原子指针交换 + 延迟回收）；自动化曲线 map **音频线程是唯一写者**（控制线程持 SpinLock 拷贝读）；命令队列 SPSC（生产者互斥串行、消费者免锁）；`Engine::tracks` 由 `engineLock` 保护（音频线程不碰）。

### 4.3 锁顺序（防死锁）

- 统一顺序：`commandLock → engineLock → controlLock`
- **禁止**在持有 engineLock 时等待消息线程（互等会死锁，见架构文档 §4.1）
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

构建产物：`build/Mixotype_artefacts/Debug/Mixotype.exe`

**Linux（实测验证于 WSL2 Ubuntu 22.04，GCC 11.4）**：依赖 `build-essential cmake ninja-build pkg-config libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxrender-dev libxi-dev libfreetype6-dev libfontconfig1-dev libcurl4-openssl-dev`（缺一个会在配置/编译期报对应头缺失，如 `ft2build.h`=freetype、`XInput2.h`=libxi）。构建目录建议放 ext4 文件系统（WSL 内）而非 `/mnt/` 挂载盘（9p I/O 慢）：

```bash
cmake -S <源码目录> -B ~/mixotype-build-linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build ~/mixotype-build-linux
```

产物：`~/mixotype-build-linux/Mixotype_artefacts/Debug/Mixotype`（ELF，字体/logo 由 POST_BUILD 拷到同目录；WSLg 下 GUI 可直接显示）。

完整工具链信息见架构文档附录（§8 开发环境配置）。

## 6. 核心约束（红线）

以下约束**违反可能导致爆音、崩溃或死锁**。完整原理见架构文档 §3–§5。

### 6.1 实时音频线程红线

- **禁止**在音频线程中使用 mutex/lock
- **禁止**在音频线程中分配内存（new/malloc/vector resize）
- **禁止**在音频线程中执行 I/O（文件/网络/打印）
- 跨线程通信使用 `std::atomic` 或 lock-free 队列
- UI 与引擎通信使用 JUCE `MessageManager::callAsync`

### 6.2 延迟回收（graveyard）模式——最重要的模式

被音频线程引用的对象（片段列表、轨道快照、插件实例、旁路标志、发送原子）被控制线程换出/移除后，**一律延迟销毁，绝不立即 delete**——即使它就是控制侧当前副本。立即 delete 会在音频线程处理中途造成 use-after-free 崩溃。判定与销毁细节见架构文档 §4.2。

### 6.3 graph 拓扑更新

所有 graph 变更必须经 `Engine::runTopologyUpdate`（消息线程执行），**不得在持有 engineLock 时等待消息线程**。见架构文档 §4.1。

### 6.4 源码与 CMake 约定

- 新增 `.cpp` 文件必须添加到 `CMakeLists.txt` 的 `target_sources()`
- `project()` 必须声明 `LANGUAGES C CXX`（JUCE 要求 C 编译器）
- 每个 JUCE 目标必须调用 `juce_generate_juce_header()`
- 头文件一律 `#pragma once`；类加 `JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR`
- 项目内头文件使用相对路径：`#include "../Audio/Engine.h"`
- **Mixotype 目标已启用 MSVC `/utf-8`**（CMakeLists.txt）：源码可安全使用 UTF-8 中文注释；移除该选项会导致中文注释被按系统代码页解读而解析失败（C2447）。改 UI 时先读 `UiDesign.md`（UI 设计规范，唯一权威）——所有颜色/字体/间距 token 集中在 `MixotypeLookAndFeel`，组件内禁止硬编码样式
- **UI 字体与产品图标（运行目录资源文件，不嵌入 exe）**：全 UI 使用 **MiSans**（免费商用，授权见 `src/ThirdParty/Fonts/MiSans-LICENSE.txt`），数字等宽。构建时 CMake `POST_BUILD` 复制两个 TTF 与 `src/Assets/logo.png` 到 exe 目录（发布时须与 exe 同目录），运行时 `getUiTypeface` 从 exe 目录惰性读取、**缺失回退系统字体**并记日志；`getAppIcon` 同模式读取 `logo.png`（缺失跳过绘制并记日志）；**UI 绘制一律用预缩放缓存变体 `getAppIcon(size)`**（渐进式减半 + bicubic 收尾、按尺寸缓存、1:1 blit 防锯齿，见 UiDesign.md §7.4），勿用原图直绘。**exe 自身平台图标（任务栏/原生标题栏/资源管理器）由 CMake `juce_add_gui_app` 的 `ICON_BIG` 在配置期从同一 PNG 生成**（Windows `icon.ico` 嵌入 exe、macOS `.icns`），勿删 `ICON_BIG` 参数与 `src/Assets/logo.png`。**勿删除字体文件、logo.png、构建复制命令或 `juce_generate_juce_header`**（JuceHeader.h 的 BinaryData include 是条件性的，移除 `juce_add_binary_data` 后自动消失）。规格见 UiDesign.md §3.1/§7.4/§8.7
- 目录职责与新增文件摆放见 [Architecture.md](Architecture.md) §2.1（UI 按功能域分子目录：`Common/` 公用控件、`Windows/` 独立窗体、`Arrangement/` 编排视图、`Mixer/` 混音台、`TrackList/` 轨道列表、`Browser/` 插件浏览器、`Transport/` 走带栏；`MainContent`/`MixotypeLookAndFeel`/`RenameOverlay`/`UiHelpers` 在根）

### 6.5 JUCE 9 API 差异

JUCE 9 移除了若干旧 API（无 `GainProcessor`/`setBypassed`/`prepare()`/`deleteThisWindow`/`Component::onMouseDown`；`addDefaultFormats()` 已删除），完整清单见架构文档 §5 第 8 条；**写码前先 grep 本地 JUCE 头确认签名**。**`File::createOutputStream()` 打开即追加**（`OPEN_ALWAYS` + 指针移到文件尾，不截断）——覆盖写文件（缓存重写/导出/渲染）前必须先 `deleteFile()`；原子覆盖用 `replaceWithText`/`replaceWithData`（临时文件+改名），追加用 `appendText`。

## 7. 开发状态

改动前先查架构文档对应章节。

**已实现**：

- 音频引擎：多轨混音、片段播放（增益/淡入淡出）、音量/声像/静音/独奏（**独奏沿路由链传播**：被独奏轨的输出链视为独奏保持可听，手动独奏编组轨激活其整棵子树）、自动化曲线（volume/pan/mute、`plugin:`/`postfader:`/`send:` 参数；音量曲线 dB 感知插值、其余线性）、循环播放（**仅当播放头实际穿越 loopEnd 时回绕到 loopStart**——起点手动定位在范围外不被拉回）、**播放到达时间轴末端（工程时长+1 分钟）自动停止**、暂停时图持续处理（电平表实时）、离线渲染导出 WAV、编组轨道与音频路由（输出可路由 master/编组/`<None>`，发送含每发送音量/声像/静音）、推子后效果链（Track 双链）、master 总线即轨道（`Engine::masterTrackId=-1`，Group 型，不可删除）。细节见架构文档 §1.1/§4
- 插件宿主：VST3 扫描（子进程 + 缓存 + 黑名单）、加载、参数读写、**旁路（host 旁路与插件内部旁路是同一属性、双向联动——insert/右键/RPC 旁路经 `processBlockBypassed` 置插件 `kIsBypass` 参数，插件编辑器内切换旁路经 100ms 扫描镜像回标志，见 Architecture.md §4.4）**、链内排序、浮动编辑器；工程打开插件延迟实例化（骨架恢复 + 消息线程 30Hz 逐个换入，见 Architecture.md §4.4）；**插件延迟补偿**——包装节点上报**有效延迟**（旁路调整后：无旁路参数插件被旁路为 0、其余为实例上报值）、图渲染序列为短路径注入延迟线对齐并行路径（见 Architecture.md §4.4）；`Engine::checkPluginLatencyChanges`（100ms timer）为防御性扫描——按有效延迟对比检测插件在构建后新报/改变的延迟与旁路翻转并触发图重建追平（VST3 `kLatencyChanged`、状态恢复切换线性相位/前瞻模式、无旁路参数插件被旁路等场景；实测常见插件延迟在创建/`prepareToPlay` 后即确定、运行中从不变化，仅延迟变化时该扫描不触发，补偿完全来自建图时采样）
- Control API：JSON-RPC 2.0 over TCP（端口 9832），方法注册表架构——每方法一个 `RpcMethod` 子类按域分组于 `src/ControlAPI/methods/`（9 域 79 方法），`Params` 按 `ParamSchema` 契约校验（-32602）、`RpcError` 统一转错误信封、资源类错误用 `-32000` 系领域码；**RPC 同步修改方法自动进入共享撤销栈**（异步 automation 除外）。**接口设计与使用手册见 `ControlApi.md`**——新增/修改 RPC 方法必须先在该文档定案契约再实现
- 工程管理：**工程目录模式**——新建对话框（名称/位置/采样率/位深/拷贝策略）确认后创建 `Name/` 目录（`Name.mxp` + `Audio/` 原始素材副本 + `Cache/` SRC 缓存 + `Peak/` 波形峰值缓存）并立即保存；`.mxp` v1.1 保存/加载（格式规范见 [ProjectFileFormat.md](ProjectFileFormat.md)）、基于整工程快照的 Undo/Redo（60 步）、未保存提示（`MessageDialog::showYesNoCancel`）、音频导入（菜单 + 拖放 + `clip.import`：按拷贝策略拷原件 → SRC 到播放采样率 + Cache 命中免转 → 波形峰值缓存同步读/写）；**Project 菜单**（工程设置——直达 Preferences 的 Projects 页；**清理缓存**——预览并删除 `Audio/Cache/Peak` 中未被当前工程状态与 undo/redo 快照引用的文件，需已保存工程，见架构文档 §4.11）；**编排视图拖放为骨架 clip + 4 个后台 worker 并行加载**（半透明骨架预览随鼠标移动、无音轨区域自动新建音轨并以首个落轨文件命名、拖到编组轨拒绝），工程打开片段先放骨架后台加载；**撤销/重做恢复复用内存中仍存活的片段音频与插件实例**（`restoreStateXml` 建 `RestorePool`，按解析路径/轨道·链·插件 id 匹配，未命中项才退回骨架与延迟实例化路径）；**视图状态随 .mxp 持久化**——播放位置（Transport `position`，仅工程加载恢复，撤销/重做不移动播放头）、时间轴缩放尺度与各轨高度（经 `ProjectManager` 视图状态回调写入 `.mxp`，**不在撤销快照内**）；Close Project（Ctrl+W）、导出对话框（范围/位深/采样率，默认 `<工程目录>/Export/`）、新建/加载工程自动切换设备采样率（失败仅记日志）。细节见架构文档 §4.3/§4.11
- UI：**整体视觉遵循设计规范，全部 token 集中在 `MixotypeLookAndFeel`**（深色三层背景 + 主题色 `accentColour` `#6C5CE7` 改一处即换主题，唯一权威 [UiDesign.md](UiDesign.md)）：启动开屏页、**双状态主界面**（无工程欢迎页/有工程 DAW 布局，状态切换经 `ProjectManager::isProjectOpen()` + `MainContent::updateLayoutForProjectState`）、主界面布局（菜单栏 28px / 工具栏 36px（JUCE `juce::Toolbar` 标准体系）/ 轨道列表 220px 可拖 160–400 / 编排视图拉伸 / 插件浏览器 300px 可拖 180–500 / 混音台 360px 可拖 300–800 / 走带栏 52px，窗口最小 960×600、默认 1280×800，见 UiDesign.md §6）、编排视图（片段编辑、自动化包络线编辑、循环区——标尺拖选新建、**拖拽边界线单独调整起点/终点**（受 Snap 吸附）、文件拖放导入、**多选**——Ctrl 点击轨道头/混音台条/车道任一处切换音轨多选成员（右键菜单 "Delete N Tracks" 一键删除所选、拖行间 border 以同一 delta 同步调整全部选中轨高度）、Shift 点击音频块切换片段多选成员（Delete/右键菜单整组删除、拖动任一片段整组同偏移移动）、**时间轴竖网格线**（与标尺刻度同源一致，见 UiDesign.md §8.1）、**缩放中心以播放头为准**——缩放滑块与菜单 Zoom 以走带位置为中心、播放头不在屏幕则以视图中心为中心（滚轮缩放保持以鼠标为中心）、底部缩放条左下角**轨道高度预设下拉框**——Min/Small/Medium/Large/Max 一键绝对高度切换、右侧 **Height 滑块**调整波形显示高度——纵轴 1x–4x 缩放、1x = 原始大小，缩放尺度与轨道高度随工程存 .mxp，见 UiDesign.md §6.5）、混音台（固定 94px 轨道条、insert/send 分割条、电平表在推子左侧 12px 列、推子 2px 细白线 + 20×14 滑块、dB 对数刻度、窗口 RMS 计量、**pan/推子下方数值示数**（30Hz 引擎投影，双击弹出编辑器改写数值，显示/输入规则见 UiDesign.md §5.4b/§8.2）、**send 条目与 insert 同构**——左侧 LED 开关（绿=启用，点击静音/取消静音）+ 点击弹出增益/声像控制弹窗（30Hz 引擎投影，见 UiDesign.md §5.9）、**insert 条目拖拽重排插件顺序**（插槽主体垂直拖动超 6px 进入重排——被拖插槽压暗 + accent 插入线指示落点，松手单次拓扑更新提交、可撤销，普通条 INSERT 与 master PRE/POST 列表同规则，见 UiDesign.md §5.9/§6.6）、**通道条选中态**（选中轨道的条显示 `--strip-selected` 微亮背景——仅背景区分、不加边框；选择三处双向同步——轨道列表行/编排视图车道/通道条空白处左键任一处发起，编排视图为源头、MainContent 30Hz 回投，选中后另一处若因滚动未显示该轨其 scroller 自动跳转显示，见 UiDesign.md §8.2/§6.6）、**通道条空白处右键 = 与轨道列表行相同的轨道菜单**（删除轨道/删除曲线 + 新建音轨/编组轨，新建插入该轨下方，见 UiDesign.md §6.6）、Master 与普通条统一，见 UiDesign.md §8.2/§6.6）、轨道列表（**分级显示轨道头**：名称行永远显示、M/S 行 <60px 隐藏、自动化下拉框+加号行 <92px 隐藏，行高 28-320px 且可逐轨不同——行间 border 拖拽调高，Height 滑块统一基高缩放；**行右键菜单**：删除轨道/删除自动化曲线 + 新建音轨/编组轨（新建轨插入被右键轨下方）；**行拖拽重排轨道顺序**——拖过 6px 进入重排、accent 插入线指示落点、松手经引擎 `moveTrack` 一次拓扑更新提交（可撤销、随 .mxp 持久化）；**轨道头滚轮转发编排视图**——垂直滚动/平移/缩放与 lane 区域一致，见 UiDesign.md §6.4）、插件浏览器（三模式+搜索）、走带栏（纯图形方形播放按钮（Play/Pause/Stop/Loop——**Loop 有范围才可用**、点击切换激活状态）+ BPM 合并控件 + 面板开关）、全局快捷键（Space、Ctrl+S/O/N/W、Ctrl+Z/Y、Home/End）、**独立窗体为自定义风格 ChromeWindow**（偏好设置/新建工程/导出/消息对话框/删除自动化曲线窗口，见 UiDesign.md §5.13/§8.5）、**偏好设置弹窗 PreferencesWindow**（左侧 tab 列表 + 页面区：Audio 设备设置 / General 语言·主题色·明暗（仅持久化暂不生效）/ Projects 编辑当前工程采样率·位深·时长（随工程存 .mxp，无工程禁用）/ Plugins 扫描路径增删 + 扫描崩溃黑名单清除；General/Plugins 经 `AppSettings` 持久化到程序目录 `preferences.xml`，见 UiDesign.md §8.4）、**插件编辑器 PluginWindow 与混音台浮动窗口 MixerWindow 为真实顶层窗口**（始终置顶、不进任务栏、未处理按键转发主窗体，见 UiDesign.md §5.13b/§5.13c）、**模态进度窗口 ProgressDialog**（无关闭按钮、文本+进度条；工程打开插件延迟实例化与导出音频时显示进度，见 UiDesign.md §5.13d）。全部视觉/控件规格见 UiDesign.md
- **删除闭环**：轨道/效果器/发送/自动化曲线的删除入口覆盖各处右键菜单与自动化参数选择器（点灭 = 确认后删除曲线，见 UiDesign.md §8.5）；删除/移动插件、删除发送、删除轨道时自动清理对应自动化曲线数据与启用状态（曲线数据经命令队列在音频线程清理，见架构文档 §4.5）

**尚未实现**（见架构文档 §6 已知限制）：录音、自动化曲线形状（贝塞尔等插值模式，现仅直折线）、片段交叉淡化/分割、共享内存跨进程监听、MIDI 录制/合成。

## 8. 调试

- 崩溃报告与日志在**程序目录**（`build/Mixotype_artefacts/Debug/` 下的 `crashes/`、`logs/`），不在用户目录
- 崩溃分析流程：读 `crashes/mixotype-*.txt` 的符号化调用栈定位 → 必要时用 `.dmp` 深挖
- JSON-RPC 冒烟测试：连 `127.0.0.1:9832`，逐行发送 `{"jsonrpc":"2.0","id":N,"method":"...","params":{}}`（注意：大响应是多行 JSON，需按括号平衡读取）

## 9. 文档导航（按需阅读决策表）

仓库文档共六份 + HTML 原型，互相引用，**以架构文档为权威**。**阅读策略：会话开始只读本文（Agents.md）；按下面改动类型按需深入对应文档，不要通读全部文档**：

| 改动类型 | 必读 | 说明 |
|---------|------|------|
| 任何改动 | 本文（Agents.md） | 定位、结构（§3）、线程模型（§4）、红线（§6）、流程（附录） |
| 改 UI 视觉/布局/控件/颜色/字体 | `UiDesign.md` | UI 设计规范（唯一权威）：token 与绘制方法清单见 §9，设计意图溯源见 §10。样式一律走 `MixotypeLookAndFeel` token，禁止硬编码（§2 约定 5） |
| 新增/修改 RPC 方法 | `ControlApi.md` | 接口设计与使用手册：接口增改**先在此定案契约再实现**（§6 参数表 + §9 三步流程） |
| 工程保存/加载/导出/撤销 | `ProjectFileFormat.md` | `.mxp` 工程文件格式规范 v1.1 |
| 引擎/线程/图/延迟回收/任一机制实现 | `Architecture.md` | 线程模型 §3、机制细节 §4、红线原理 §5、已知限制 §6、开发环境附录 §8 |
| 理解产品定位（对外介绍/新人上手） | `ProductIntroduction.md` | 产品"是什么、为谁解决什么问题"；非开发场景 |
| 预览布局与 Resize 行为 | `prototypes/` | HTML 原型（`main-interface.html` / `audio-settings.html`，浏览器打开）；仅供追溯 |

> 规则：**动手前必读**对应文档——改 UI 前读 UiDesign.md、改 RPC 前读 ControlApi.md、动引擎/图/线程前读 Architecture.md 相关章节；文档与实际实现脱节时，以代码为准并同步修正文档（§2 约定 2）。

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
- [ ] 功能/文档/架构相关改动已同步 `docs/` 下全部文档（含 `Agents.md`）

### 已知问题

- **C4819 编码警告**：JUCE 源码中的 harfbuzz 库含非 ASCII 字符产生此警告，可忽略。
- **JuceHeader.h 未生成**：若编译报错 `无法打开包括文件: "JuceHeader.h"`，检查 CMakeLists.txt 是否调用了 `juce_generate_juce_header()`。
- **CMake 4.x 与 JUCE 版本文件不兼容**：vendored JUCE 的 `CMakeLists.txt` 使用 `SameMajorVersion`（`ExactVersion` 已被 CMake 4 移除；升级 JUCE 后需重新应用）。细节见架构文档 §8.6。
- **JUCE 内存字体注册表单例退出崩溃**：`juce_Typeface.cpp` 的 `StoredMemoryFonts` 修补为有意泄漏（堆分配不销毁），规避静态析构阶段擦除已销毁 `std::list` 触发的 MSVC 断言（"list erase iterator outside range"）；升级 JUCE 后需重新应用。细节见架构文档 §8.6。
