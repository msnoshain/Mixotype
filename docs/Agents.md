# Agents.md — Mixotype DAW 开发指南

> 本文档面向接手开发的 AI agent 与人类开发者，是项目的工作手册：说明项目是什么、怎么构建、有哪些不可逾越的红线、以及开发的固定流程。
> **阅读策略**：会话开始只读本文即可获得项目的准确定位、代码工程结构（§3）、线程模型（§4）与全部红线（§6）；涉及具体修改时再按需深入 docs/ 对应文档（决策表见 §9）——**不要通读全部文档**。
> 文档是工作的权威依据，动手前请先阅读本文，再按修改类型阅读对应文档。

---

## 1. 项目概述

Mixotype 是一个面向 AI 自动混音研究的数字音频工作站（DAW）。产品核心定位："AI 原生"混音工作台——**AI agent 是产品的第一类用户**：通过 TCP 上的 JSON-RPC 接口（端口 9832，9 域 92 方法）像混音师一样实时操作混音、经环形缓冲实时监听混音结果，形成感知—行动闭环；人工在图形界面中与 AI 同台协作细调（**共享撤销栈**，人机互不覆盖，人类保留最终控制权）。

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
| `src/UI/` | 界面组件：按功能域分子目录（Common/Windows/Arrangement/Mixer/TrackList/Browser/Transport；MainContent/MixotypeLookAndFeel/RenameOverlay/UiHelpers/TextRefreshable 在根） |
| `src/Utils/` | 通用工具：命令队列、环形缓冲、音频加载、日志、崩溃捕获、I18n（翻译表加载与语言切换，见 I18n.md） |
| `src/Assets/` | 自产资源：logo.png（CMake ICON_BIG 生成平台图标 + 运行目录拷贝，见 §6.4）、lang/（UI 翻译表 .juce，构建拷贝到 exe 目录，规范见 I18n.md）、svg_icon/（图标 SVG 源件——轨道类型图标与图钉，转译为 Path 入库 UiHelpers，仅作交付源件，见 UiDesign.md §7.5/§7.5b） |
| `tools/` | 开发期工具（不入构建）：svg2juce.py（SVG → JUCE Path 转译脚本，图标交付用，见 UiDesign.md §7） |

### 3.2 运行时依赖与数据流

运行时依赖图与数据流图见 [Architecture.md](Architecture.md) §2.2/§2.3。核心路径：RPC/UI 命令 → `CommandDispatcher` → Engine（engineLock 串行）；音频设备回调每 block 排空命令队列 → 应用自动化 → 图处理 → 输出到设备 + 写入监听环形缓冲。

### 3.3 核心机制速览（细节见架构文档 §4 对应小节）

| 机制 | 一句话要点 | 架构文档 |
|------|-----------|---------|
| 图构建与拓扑更新 | 两遍构建（TrackProcessor → 插件链 → 发送分支（pre-fader）→ TrackBaseNode → 输出目标）；**一切图变更经消息线程 `runTopologyUpdate`**；轨道指针 + 自动化目标快照随渲染序列原子发布 | §4.1 |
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

> 完整总表见 [Architecture.md](Architecture.md) §3.2。核心模式：**音频线程只读不可变快照**（轨道指针 `audioTrackArray`、Clip 列表——原子指针交换 + 延迟回收）；自动化曲线 map **音频线程是唯一写者**（控制线程持 SpinLock 拷贝读）；命令队列 MPSC（生产者小锁串行、消费者免锁）；`Engine::tracks` 由 `engineLock` 保护（音频线程不碰）。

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
- **UI 国际化（i18n）**：所有用户可见字符串经 `juce::translate()` 接入，翻译表为 `<exe>/lang/*.juce`（构建从 `src/Assets/lang/` 拷贝，缺失回退英文，与字体同款惰性加载）；语言切换立即生效（`TextRefreshable` 走查刷新，见 I18n.md）；RPC 错误消息与日志保持英文。**改 UI 字符串必须同步翻译表**，规范见 [I18n.md](I18n.md)
- 目录职责与新增文件摆放见 [Architecture.md](Architecture.md) §2.1（UI 按功能域分子目录：`Common/` 公用控件、`Windows/` 独立窗体、`Arrangement/` 编排视图、`Mixer/` 混音台、`TrackList/` 轨道列表、`Browser/` 插件浏览器、`Transport/` 走带栏；`MainContent`/`MixotypeLookAndFeel`/`RenameOverlay`/`UiHelpers` 在根）

### 6.5 JUCE 9 API 差异

JUCE 9 移除了若干旧 API（无 `GainProcessor`/`setBypassed`/`prepare()`/`deleteThisWindow`/`Component::onMouseDown`；`addDefaultFormats()` 已删除），完整清单见架构文档 §5 第 8 条；**写码前先 grep 本地 JUCE 头确认签名**。**`File::createOutputStream()` 打开即追加**（`OPEN_ALWAYS` + 指针移到文件尾，不截断）——覆盖写文件（缓存重写/导出/渲染）前必须先 `deleteFile()`；原子覆盖用 `replaceWithText`/`replaceWithData`（临时文件+改名），追加用 `appendText`。

## 7. 开发状态

改动前先查架构文档对应章节。

**已实现**（细节见 Architecture.md §1.1 功能清单与 §4 对应机制小节）：

- **音频引擎**：多轨混音、片段播放（淡入淡出/曲线形状/增益/片段静音/反向播放/分割——分割一次快照交换切出两段、共享音频数据零拷贝，后半段内容窗口经 `sourceOffset` 从切点延续（绝不重放源开头）、增益包络在切点分割/交叉淡化——重叠片段早者淡出晚者淡入/归一化——复制缓冲缩放并重建峰值缓存/**增益包络**——片段内点列线性斜坡，音频线程零分配；**增益调整开关**——关闭时包络惰性（点列保留、音量平直）/**离线时间伸缩**（WSOLA，变速不变调，长度跟随伸缩结果）/**离线移调**（伸缩+重采样，变调不变速，长度不变；两者均烘焙新缓冲、撤销可恢复）、**轨道工作模式（单声道/立体声）**（audio 轨可切换：立体声轨复制单声道片段、单声道轨 `(L+R)/2` 下混立体声片段——转换在 `Track::renderClips`，原始音频不改；单声道轨声像为等功率放置；右键创建默认立体声、拖入创建按文件声道数定模式；group/FX/midi 恒立体声；`track.setMode` RPC 可切换）、音量/声像/静音/独奏（独奏沿路由链传播、输出目的地跟随独奏；发送边仅 FX 轨跟随独奏）、自动化曲线（volume/pan/mute、`plugin:`/`postfader:`/`send:`）、循环播放、播放到达时间轴末端自动停止、编组轨道、FX 轨与音频路由（FX 轨不可独奏、跟随发送源独奏；拖效果器至 send 槽空白处自动建 FX 轨并路由；发送含每发送音量/声像/静音）、推子后效果链、master 总线即轨道（`Engine::masterTrackId=-1`，Group 型，不可删除）、离线渲染导出 WAV（可取消——进度窗口取消按钮中断渲染并删除临时文件）、**实时导出**（导出对话框勾选 "Real-time export"：正常播放同时录制 master 输出，可选导出时设备静音；时长 = 实际播放时长）——见 Architecture.md §1.1/§4.1/§4.5/§4.10
- **插件宿主**：VST3 扫描（子进程 + 缓存 + 黑名单）、加载、参数读写、旁路（host 与插件内部旁路是同一属性、双向联动）、链内排序、浮动编辑器；工程打开插件延迟实例化（骨架恢复 + 消息线程逐个换入）；插件延迟补偿（有效延迟 + 延迟线对齐 + 防御性扫描）——见 Architecture.md §4.4/§4.7
- **Control API**：JSON-RPC 2.0 over TCP（端口 9832），方法注册表架构（9 域 92 方法）、`ParamSchema` 契约校验（-32602）、`RpcError` 统一错误信封、资源类错误用 `-32000` 系领域码；RPC 同步修改自动进共享撤销栈（异步 automation 除外）——接口设计与使用手册见 [ControlApi.md](ControlApi.md)（新增/修改 RPC 方法先在该文档定案契约再实现）
- **工程管理**：工程目录模式（新建对话框创建 `Name/` 目录并立即保存）、`.mxp` v1.2 保存/加载（v1.0/v1.1 文件向后兼容，见格式规范 §9）、基于整工程快照的撤销/重做（60 步）、未保存提示、音频导入（菜单 + 拖放 + `clip.import`）、Project 菜单（工程设置/清理缓存）、编排视图拖放为骨架 clip + 后台 worker 并行加载、撤销/重做恢复复用内存中仍存活的片段音频与插件实例、视图状态随 `.mxp` 持久化（播放位置/缩放尺度/轨道高度，不在撤销快照内）、Close Project、导出对话框、自动切换设备采样率——见 Architecture.md §4.3/§4.11，格式规范见 [ProjectFileFormat.md](ProjectFileFormat.md)
- **UI**：启动开屏页、双状态主界面（欢迎页/DAW 布局）、编排视图（片段编辑——移动/修剪/删除/复制、**剪贴板复制/剪切/粘贴（Ctrl+C/X/V，粘贴到播放头）、分割（播放头 Ctrl+E/循环点/全部选中，引擎一次快照交换切两段）、片段静音与反向（右键菜单切换，静音变暗、反向波形镜像）、拖拽式淡化手柄（片段上角直接拖动创建/调整淡化）、淡化曲线形状（右键 Fade Shape 子菜单：线性/对数/指数/余弦，阴影斜边同步按曲线绘制）、归一化（右键 Normalize，数值输入目标 dBFS）、交叉淡化（重叠片段右键 Create Crossfade）、磁吸对齐（两种方式可多选：网格线按精度吸附小节/节拍线、音频块吸附全部片段起始/结束位置 8px 容差，取最近者；均关闭则无吸附——拖拽/修剪/粘贴/导入/分割/标尺单击跳转共用）、框选（空 lane 拖框跨轨多选，accent 半透明选择框）、**增益包络/增益调整（右键 Gain Adjustment 开关：开启后片段内出现 accent 自动化折线（无点时播种平直 1.0 曲线）、波形振幅随曲线缩放、音量随曲线变化；关闭后曲线隐藏、波形复原、音量平直——包络点保留可重新开启；编辑交互与轨道自动化曲线同构：双击折线附近加点（关闭时双击本体 = 开启并加点）、拖点（时间钳制邻居间、拖拽示数 tip）、右键控制点键入 dB 示数、Delete/Backspace 删除悬停点、菜单 Clear Envelope 清空并关闭）**、离线时间伸缩/移调（右键 Time Stretch.../Pitch Shift... 数值输入，烘焙新音频、撤销恢复）**、自动化包络线编辑、循环区、多选、时间轴竖网格线、缩放中心以播放头为准、底部缩放条横跨全宽（全局 M/S 静音/独奏总开关 + 轨道高度预设下拉框 + 时间轴 zoom 滑块 + 横向滚动条）+ Height 滑块、**立体声片段上下分声道波形**（只看片段自身声道数，与轨道模式无关））、混音台（94px 轨道条、insert/send 分割条、电平表在推子左侧列（**立体声轨左右拆分 L/R 两条**）、dB 对数推子、数值示数、**推子侧 dB 刻度（0/-3/-6/-12/-24 数字 + 电平表对应刻度线与数值，随推子区高度自适应隐藏防重叠）**、send 条目与 insert 同构、插槽拖拽重排、插槽右键菜单参数复制/粘贴（同款效果器间参数迁移——Paste 仅当目标插件 id 与剪贴板一致时可用、一次撤销动作）、通道条选中态与轨道菜单、Master 与普通条统一、标题行右上角弹出/关闭按钮——弹出为浮动窗口、关闭隐藏混音台且与走带栏开关同路径）、轨道列表（分级显示轨道头——名称前轨道类型图标（Audio/Group/FX 各配 Path 图标，混音台条名称上方同源，UiDesign.md §7.5）、**audio 轨 M/S 行第三按钮切换工作模式（mono/stereo 单圆环/双圆环，与混音台同源）**、行右键菜单、行拖拽重排、滚轮转发编排视图）、插件浏览器（三模式 + 搜索）、走带栏（纯图形播放按钮、Loop 有范围才可用、BPM 合并控件、面板开关）、**工具栏片段模块**（模块间 1px `--border-default` 竖线分隔，自绘 `ToolbarModuleSeparator`：8px 宽、竖线与相邻控件各留约 4px 边距；`ToolModule` 三键鼠标工具切换——Select（默认交互）/ Pan（漫游：标尺下方拖拽二维平移视图、片段不交互、手掌光标）/ Split Tool（点击片段在点击处分割、受 Snap 影响、一次撤销；激活时编排视图跟随鼠标显示黄色分割预览线——与分割同一 Snap 吸附，指示实际落点）；`ClipProcessModule`：Normalize/Reverse/Time Stretch/Pitch Shift/Crossfade 图标按钮——24×24 方形、悬停提示、30Hz 投影可用性（无选中禁用/重叠对/Reverse toggle 高亮）、参数类操作弹数值框批量应用一次撤销；标签宽度随翻译文字自适应、文字/按钮一律左对齐，图标源件 `svg_icon/` 经 svg2juce 入库 `UiHelpers::clipToolIconPath`，见 UiDesign.md §6.8）、全局快捷键（Space、Ctrl+S/O/N/W、Ctrl+Z/Y、Ctrl+C/X/V、Ctrl+E、Home/End）、独立窗体家族（ChromeWindow/PreferencesWindow/PluginWindow/MixerWindow/ProgressDialog；**导出进度窗口带取消按钮**——中断导出并删除临时文件）、**界面国际化**（英语 + 简体中文；偏好设置 General 页语言下拉框由 `lang/` 目录推导、切换立即生效；首次启动跟随系统语言）——全部视觉/控件规格唯一权威见 [UiDesign.md](UiDesign.md)（布局 §6、控件 §5、面板细则 §8），字符串与翻译规范见 [I18n.md](I18n.md)
- **删除闭环**：轨道/效果器/发送/自动化曲线的删除入口覆盖各处右键菜单与自动化参数选择器；链结构变更自动清理对应自动化曲线数据与启用状态——见 Architecture.md §4.5

**尚未实现**（见 Architecture.md §6 已知限制）：录音、自动化曲线形状（贝塞尔等插值模式，现仅直折线）、共享内存跨进程监听、MIDI 录制/合成。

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
| 改 UI 字符串/新增语言 | `I18n.md` | 界面国际化规范（唯一权威）：字符串一律包 `juce::translate()`、长驻组件实现 `TextRefreshable`、改字符串必须同步 `src/Assets/lang/zh-CN.juce`、新增语言流程 |
| 新增/修改 RPC 方法 | `ControlApi.md` | 接口设计与使用手册：接口增改**先在此定案契约再实现**（§6 参数表 + §9 三步流程） |
| 工程保存/加载/导出/撤销 | `ProjectFileFormat.md` | `.mxp` 工程文件格式规范 v1.2 |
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
