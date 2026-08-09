# Agents.md — Mixotype DAW 开发指南

> 本文档面向接手开发的 AI agent 与人类开发者，是项目的工作手册：说明项目是什么、怎么构建、有哪些不可逾越的红线、以及开发的固定流程。
> **阅读策略**：会话开始只读本文即可获得项目的准确定位、代码工程结构（§3）、线程模型（§4）与全部红线（§6）；涉及具体修改时再按需深入 docs/ 对应文档（决策表见 §9）——**不要通读全部文档**。
> 文档是工作的权威依据，动手前请先阅读本文，再按修改类型阅读对应文档。

---

## 1. 项目概述

Mixotype 是一个面向 AI 自动混音研究的数字音频工作站（DAW）。产品核心定位："AI 原生"混音工作台——**AI agent 是产品的第一类用户**：通过 TCP 上的 JSON-RPC 接口（端口 9832，9 域 78 方法）像混音师一样实时操作混音、经环形缓冲实时监听混音结果，形成感知—行动闭环；人工在图形界面中与 AI 同台协作细调（**共享撤销栈**，人机互不覆盖，人类保留最终控制权）。

技术栈：**C++17 + JUCE 9 + CMake**，Windows（MSVC / Visual Studio 2026）为主要平台，应用完全便携（所有持久化文件位于程序目录）。

产品定位的完整论述（痛点/解法/应用价值）见 [ProductIntroduction.md](ProductIntroduction.md)——非开发场景，一般不必读。

## 2. 工作约定（用户已授权）

1. **代码修改、调试、编译、测试可直接执行，无需再次确认**——用户已明确授权。
2. **每次功能增删改后，必须检查 `docs/` 下全部文档（含本文档 `Agents.md` 自身）是否需要同步更新**——文档是后续 agent 的权威依据，与实际实现脱节会造成误导。重点核对：架构文档（功能清单、线程模型、已知限制）、工程格式规范、本文件（开发状态、规则；§3 结构速览与架构文档 §2 同步维护）。
3. **代码质量红线**——所有代码必须符合软件工程规范：清晰有条理、人类工程师可读可修改；重复出现两次以上的相同逻辑要抽取为函数/辅助类（必要封装与代码复用），但**不要过度设计**——不为可能永远不会出现的需求引入抽象层、模板或框架；命名自解释、注释说明"为什么"而非"是什么"、控制函数长度与耦合（调用关系清晰、依赖方向单一）。写代码前先看相邻代码的风格并保持一致。
4. **UI 控件状态同步**——引擎参数可能通过多种途径变化（控件自身操作、右键菜单、RPC 命令、自动化曲线等）。任何展示引擎状态的控件都必须从引擎状态同步（周期性轮询或事件驱动），**控件状态是引擎状态的投影，不是独立副本**——只响应自身操作而不回读引擎，会在其他途径改变参数时留下过期的控件状态（违反示例：插槽旁通按钮只在自己的 onClick 写引擎而不回读旁路状态，右键菜单 bypass 后按钮图标不更新）。新增/修改控件时检查：引擎状态从别处改变后，该控件是否会更新。
5. **UI 代码必须符合设计规范（强制红线）**——任何涉及 UI 的代码更改（视觉、布局、新控件、颜色、字体、间距）必须以 `UiDesign.md`（UI 设计规范，唯一权威）为准则：颜色/字体/间距一律引用 `MixotypeLookAndFeel` token 常量，**禁止在组件中硬编码样式或魔法数值**；新增控件样式先查规范对应章节；与规范不一致的实现必须同步更新规范而不是放任偏离。参考：UI 开发状态见本文件 §7，token 与绘制方法清单见规范 §9。
6. **git 提交信息规范（红线）**——**始终使用英文撰写提交信息**，且**风格与仓库既有提交保持一致**：遵循既有格式（`feat:`/`fix:`/`docs:`/`chore:` 等类型前缀 + 单行主题，必要时附详情），只描述本次改动的实质内容；**提交信息中不得出现任何 AI agent 协作、共同创作（co-authorship）的信息**：不附加 `Co-Authored-By` 等署名行，不使用 "AI"/"Claude"/"agent" 协作或"共同创作"等措辞（见附录"固定流程"第 2 条）。

## 3. 代码工程结构

> 结构速览——回答"代码在哪、依赖怎么走、核心机制是什么"，是改动前的定位地图。与架构文档 §2 同步维护，细节以架构文档为准。

### 3.1 目录结构

```
src/
├── App/                          # 应用入口与工程管理
│   ├── Main.cpp                  # 入口；静态安装 CrashHandler（最早时机）
│   ├── MixotypeApplication.h/cpp # JUCEApplication：装配全部组件（成员即依赖图）
│   ├── StartupSequence.h/cpp     # 启动状态机：音频设备→引擎→插件扫描（Timer 驱动，开屏页进度）
│   └── ProjectManager.h/cpp      # 工程目录模式（Name.mxp + Audio/ 原件副本 + Cache/ SRC 缓存 + Peak/ 波形峰值缓存）、save/load/new/close（采样率/位深/拷贝策略元数据；closeProject 进入无工程状态）、isProjectOpen、导入（拷贝+SRC+峰值）、导出（范围/位深/采样率）、设备采样率自动切换、时长计算
├── Audio/                        # 音频引擎核心（线程红线见 §6.1）
│   ├── Engine.h                  # 引擎类定义（全部成员与声明）
│   ├── Engine.cpp                # 生命周期、传输、命令队列、音频回调、离线渲染、延迟回收、自动化应用
│   ├── EngineTrackManagement.cpp # 轨道/发送/插件/片段管理（控制线程 API，改动后触发图重建）
│   ├── EngineGraph.cpp           # 图构建：快照发布、拓扑更新、节点连线、路由环检测
│   ├── Track.h/cpp               # 轨道：参数/颜色/片段/插件链（推子前+推子后双链）/发送列表（控制线程持有）
│   ├── AutomationSystem.h/cpp    # 自动化曲线存储与插值
│   ├── TrackProcessor.h          # Track 的图包装节点（含播放位置指针，片段混音）
│   ├── TrackGainNode.h           # 每轨推子节点：volume/pan + 输出电平表（窗口 RMS 计量，推子后插件链在其后取信号）
│   ├── PluginProcessorNode.h     # 插件实例的图包装节点（含旁路标志指针）
│   └── SendLevelNode.h           # 每发送增益/静音节点（读 SendEntry 原子，平滑增益）
├── PluginHost/                   # 插件扫描与实例化
│   ├── PluginScanner.h/cpp       # 插件发现：子进程扫描 + XML 缓存 + 黑名单
│   ├── PluginFactory.h/cpp       # 插件实例化（按路径/ID/描述）
│   └── ScanProtector.cpp         # 扫描入口（平台守卫：Windows SEH 保护；POSIX 无保护——扫描始终在子进程）
├── ControlAPI/                   # AI 控制层（接口权威见 ControlApi.md）
│   ├── JsonRpcServer.h/cpp       # TCP 服务器：逐行 JSON-RPC 2.0
│   ├── CommandDispatcher.h/cpp   # 注册表分发：查找方法→契约校验→执行→错误信封（串行化）
│   ├── RpcMethod.h               # 方法抽象基类 + RpcError 异常 + ParamSchema 参数契约 + -32000 系领域错误码
│   ├── Params.h/cpp              # 类型安全参数解析器（validateParams 按契约校验）
│   ├── MethodRegistry.h          # 方法名 → RpcMethod 注册表（构造时注册，重复注册断言）
│   ├── ExecutionContext.h/cpp    # 依赖注入（Engine/PluginFactory/ProjectManager/设备/监听）+ requireTrack 等资源助手
│   ├── Methods.h                 # 各域注册函数声明
│   ├── methods/                  # 按域分组的方法实现（每方法一个 RpcMethod 子类 + 注册一行）
│   │   ├── ProjectMethods.cpp        ├── HistoryMethods.cpp
│   │   ├── TransportMethods.cpp      ├── TrackMethods.cpp
│   │   ├── ClipMethods.cpp           ├── PluginMethods.cpp
│   │   ├── AutomationMethods.cpp     ├── AudioMethods.cpp
│   │   └── SystemMethods.cpp
│   └── AudioMonitor.h/cpp       # 主输出 → 环形缓冲（AI 监听；记录通道/采样率/容量供 getMonitorInfo）
├── UI/                           # 界面组件（按功能域分子目录：Common/Windows/Arrangement/Mixer/TrackList/Browser/Transport）
│   ├── MainContent.h/cpp         # 主界面框架：菜单栏 + 各面板布局 + 文件动作（各面板的组装点）
│   ├── MixotypeLookAndFeel.h/cpp # 深色主题（全部样式 token 唯一来源，各子目录组件经 ../MixotypeLookAndFeel.h 引用）
│   ├── RenameOverlay.h/cpp       # 共享双击改名浮层（轨道列表与混音台复用）
│   ├── UiHelpers.h               # 共享 UI 辅助：菜单跟随鼠标锚点、清整条自动化曲线
│   ├── Common/                   # 公用控件（跨域通用组件）
│   │   ├── ToolBarFactory.h/cpp  # 工具栏模块工厂（juce::ToolbarItemFactory 子类：模块注册表 + createItem）
│   │   └── TimeAxisModule.h/cpp  # 时间轴设置模块（juce::ToolbarItemComponent 子类：拍号/Snap/Follow，30Hz 轮询引擎）
│   ├── Windows/                  # 独立窗体
│   │   ├── ChromeWindowBase.h/cpp # 自定义风格窗体共享行为基类：非原生标题栏 DocumentWindow（标题栏拖动协调 + 关闭按钮常驻可用 + 自绘 1px 边框；纯 JUCE，规格 UiDesign.md §5.13）
│   │   ├── ChromeWindow.h/cpp    # 自定义风格窗体：26px 细标题栏 + 产品图标 + 品牌字 + 关闭按钮（ChromeWindowBase 子类，规格 UiDesign.md §5.13）
│   │   ├── PluginWindow.h/cpp    # 插件编辑器窗口（ChromeWindowBase 子类：24px 标题栏——Mixotype 品牌字 + "Insert - 插件名"（无产品图标）+ 关闭按钮；始终置顶、不进任务栏；未处理按键转发主窗体，规格 UiDesign.md §5.13b）
│   │   ├── MixerWindow.h/cpp     # 混音台浮动窗口（ChromeWindowBase 子类：24px 标题栏 "Mixer" + 关闭（隐藏）/最大化还原/左下箭头停靠按钮；始终置顶、不进任务栏；未处理按键转发主窗体；停靠 MixerPanel 重挂载为内容，规格 UiDesign.md §5.13c）
│   │   ├── StartupWindow.h/cpp   # 启动开屏页（控制台文本显示，启动序列逐行输出）
│   │   ├── AudioSettingsPanel.h/cpp # 音频设备设置（菜单打开，宿主为 ChromeWindow）
│   │   ├── NewProjectDialog.h/cpp # 新建工程对话框（名称/位置/采样率/位深/拷贝策略；确认后创建工程目录并保存空工程）
│   │   ├── MessageDialog.h/cpp    # 自定义消息弹窗（ChromeWindow 子类：OK / Yes-No-Cancel，模态自销毁，规格 UiDesign.md §8.5）
│   │   ├── WelcomePage.h/cpp    # 欢迎页（无工程状态）：左上角 105×105 产品图标（logo.png）+ 40px 大标题英文问候语（同行、间距 32px）+ 两行居中 New/Open Project 按钮（见 UiDesign.md §8.7）
│   │   └── ExportDialog.h/cpp    # 导出对话框（输出路径/范围/位深/采样率，默认 工程目录/Export/）
│   ├── Arrangement/              # 编排视图（按职责拆 4 文件）
│   │   ├── ArrangementView.h/cpp # 类定义 + 核心：生命周期、布局、几何、滚动条、缩放、paint 入口
│   │   ├── ArrangementViewRendering.cpp   # 内容绘制：标尺/lane/clip/波形/包络线/循环区
│   │   ├── ArrangementViewEditing.cpp     # 交互：鼠标/键盘/文件拖放、clip 编辑、值编辑窗口、文件导入
│   │   ├── ArrangementViewAutomationEditing.cpp # 自动化曲线编辑（加点/拖点/删点）
│   │   └── AutomationParamPicker.h/cpp # 自动化参数选择树（基础/插入/发送 三类，CallOutBox 弹出）
│   ├── Mixer/                    # 混音台（按职责拆 3 文件）
│   │   ├── MixerPanel.h/cpp      # 面板级：布局（轨道条水平滚动视口 + master 固定右侧）、timer 同步、插件窗口、发送菜单、插件拖放
│   │   ├── MixerStrips.cpp       # TrackStrip/MasterStrip：构建、布局、引擎状态同步、FX 菜单（Master 与普通条统一：INSERT/POST-FADER 双链插槽、M/S、Pan、推子-电平表融合）
│   │   └── MixerStripComponents.cpp # 槽位组件：insert（pre/post 双链复用）/send 槽、加号按钮、分割条与拖拽
│   ├── TrackList/                # 左侧轨道列表
│   │   ├── TrackPanel.h/cpp      # 轨道列表（悬浮表头：行与 lane 对齐、垂直滚动同步、rowsHost 容器裁剪滑出行；三行式轨道头：名称 / M-S toggle（与混音台绑定引擎 mute/solo）/ 自动化下拉框 + 加号按钮）
│   │   └── ColorPicker.h/cpp     # 轨道颜色选择
│   ├── Browser/                  # 插件浏览器
│   │   └── PluginBrowser.h/cpp   # 插件浏览器（三模式 + 搜索）
│   └── Transport/                # 走带栏
│       └── TransportBar.h/cpp    # 走带栏：播放控制（纯图形方形按钮）+ BPM 合并控件 + 位置 + 面板开关（混音台/插件浏览器显示切换，右缘固定）
└── Utils/                        # 通用工具
    ├── AudioCommandQueue.h       # lock-free 命令队列（规格 S6）
    ├── RingBuffer.h              # SPSC lock-free 环形缓冲
    ├── AudioFileUtils.h/cpp      # 音频文件加载（共享；SRC 到目标采样率——4 点 Lagrange，注意 JUCE 9 process 参数语义：第 4 参=输出数、返回消耗输入数、speedRatio=源/目标；Cache 读写——源路径+大小+mtime 哈希命名；波形峰值缓存读取/生成 Peak/<hash>@<rate>.pk）
    ├── ClipPeaks.h/cpp           # 波形绘制峰值金字塔（三级 min/max 块 256/4096/65536 采样，磁盘持久化；编排视图按缩放选层级，每像素列 1-16 块读取）
    ├── TrackColor.h/cpp          # HSL 轨道配色派生
    ├── AppLogger.h/cpp           # 文件日志（轮转）
    ├── GainConversions.h         # dB 对数刻度转换（推子/电平表/自动化共用）
    ├── LevelDetector.h           # 电平表窗口 RMS 检测（逐 block RMS + 300ms 单极点平滑，实时安全）
    └── CrashHandler.h/cpp        # 纯 Win32 崩溃捕获（minidump+符号栈）
```
```
src/Assets/                      # 自产资源（非第三方；新增自产资源放此处）
└── logo.png                     # 产品图标 1024×1024（CMake ICON_BIG 配置期生成平台图标——Windows icon.ico 嵌入 exe / macOS .icns；构建时 POST_BUILD 拷贝到 exe 目录供 UI 惰性加载，见 §6.4）
```

### 3.2 运行时依赖与数据流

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

```
AI agent ──JSON-RPC──► JsonRpcServer ──► CommandDispatcher
                                          ├─ 读/写 Engine（engineLock 串行）
                                          ├─ 自动化写 → AudioCommandQueue（lock-free）
                                          └─ 工程操作 → ProjectManager
音频设备 ◄──AudioDeviceManager──► Engine::audioDeviceIOCallbackWithContext
              └─ 每 block：drain 命令队列 → updateAutomation → graph.processBlock
                 → 输出到设备 + 写入 AudioMonitor 环形缓冲
```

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
| **消息线程** | UI、JUCE timer、graph 拓扑更新、插件编辑器 | 无特别限制，但不得阻塞过久 |
| **RPC 线程**（每客户端） | JSON-RPC 处理（全程持 commandLock 串行） | 不得直接改 graph 拓扑（见架构文档 §4.1） |

### 4.2 共享数据保护方式总表

| 数据 | 保护方式 | 读写方 |
|------|---------|--------|
| volume/pan/mute/solo（Track）、masterVolume/position/bpm/playing | `std::atomic` | 任意线程 |
| `Engine::tracks` 向量 | `engineLock`（CriticalSection） | 控制线程（UI+RPC），音频线程**不碰** |
| 轨道指针快照 `audioTrackArray` | 原子指针交换 + 延迟回收 | 控制线程写，音频线程只读 |
| 插件链向量（Track）、名称/颜色/片段控制侧 | `controlLock` | 控制线程 |
| Clip 列表 | 不可变快照 + 原子指针交换 + 延迟回收 | 控制线程写，音频线程只读 |
| 自动化 curves map | `juce::SpinLock`；**音频线程是唯一写者** | 写：音频线程（drain 时）；读：音频线程（免锁）+ RPC（持锁拷贝） |
| 命令队列 | SPSC ring（生产者互斥串行，消费者免锁） | 生产者=RPC/UI，消费者=音频线程 |
| `ProjectManager::currentFile` / `pendingPlugins` / `importQueue` | 各自 CriticalSection（`currentFileLock`/`pendingPluginsLock`/`importQueueLock`） | 写=RPC 线程（load/save 等）或消息线程扫描，读=另一侧——RPC `project.load` 期间 30Hz 扫描并发运行 |
| AudioMonitor 环形缓冲 | SPSC 原子指针 | 写=音频线程，读=AI 进程线程 |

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
- 目录职责与新增文件摆放见 §3.1（UI 按功能域分子目录：`Common/` 公用控件、`Windows/` 独立窗体、`Arrangement/` 编排视图、`Mixer/` 混音台、`TrackList/` 轨道列表、`Browser/` 插件浏览器、`Transport/` 走带栏；`MainContent`/`MixotypeLookAndFeel`/`RenameOverlay`/`UiHelpers` 在根）

### 6.5 JUCE 9 API 差异

JUCE 9 移除了若干旧 API：无 `GainProcessor`/`setBypassed`/`prepare()`/`deleteThisWindow`/`Component::onMouseDown`；`addDefaultFormats()` 已删除（用 `addDefaultFormatsToManager`）。**`File::createOutputStream()` 打开即追加**（`OPEN_ALWAYS` + 指针移到文件尾，不截断）——覆盖写文件（缓存重写/导出/渲染）前必须先 `deleteFile()`；原子覆盖用 `replaceWithText`/`replaceWithData`（临时文件+改名），追加用 `appendText`。**写码前先 grep 本地 JUCE 头确认签名**（详见架构文档 §5 第 8 条）。

## 7. 开发状态

改动前先查架构文档对应章节。

**已实现**：

- 音频引擎：多轨混音、片段播放（增益/淡入淡出）、音量/声像/静音/独奏、自动化曲线（volume/pan/mute、`plugin:<i>:<p>`、`postfader:<i>:<p>`、`send:<i>:volume|mute`，经自动化目标快照应用、音频线程零分配；**音量曲线 dB 感知插值**——与编辑器 dB Y 轴一致，其余参数线性插值）、循环播放、**暂停时图持续处理**（电平表实时反映轨道电平——片段与设备输出静音，见架构文档 §4.5）、离线渲染导出 WAV、编组轨道与音频路由（输出可路由 master/编组/`<None>`，发送含每发送音量/静音，编组轨不承载片段）、**推子后效果链**（Track 双链：`plugins` 推子前 + `postFaderPlugins` 推子后，图内位于 `TrackGainNode` 之后）、**master 总线即轨道**（`Engine::masterTrackId=-1`，Group 型，创建于 `initialise()`、`clearAllTracks()` 保留复位、不可删除、不在 `getAllTracks()`/`track.list` 中；其 M/S/Pan/双链插件全部复用 Track 基础设施）。细节见架构文档 §1.1/§4
- 插件宿主：VST3 扫描（子进程 + 缓存 + 黑名单）、加载、参数读写、旁路、链内排序、浮动编辑器；**工程打开插件延迟实例化**（骨架恢复 + 消息线程 30Hz 逐个换入，见 Architecture.md §4.4）
- Control API：JSON-RPC 2.0 over TCP（端口 9832），**方法注册表架构**——每方法一个 `RpcMethod` 子类按域分组于 `src/ControlAPI/methods/`（9 域 78 方法），`MethodRegistry` 按方法名注册、`Params` 按 `ParamSchema` 契约校验参数（缺必填/类型不符 → `-32602`）、`RpcError` 统一转错误信封；资源类错误用 `-32000` 系领域码（TrackNotFound/PluginNotFound/…）。**接口设计与使用手册见 `ControlApi.md`**——含 `clip.*` 独立域（片段以 trackId+clipIndex 定位）、`history.*` 撤销域（与 UI 共享撤销栈）、**插件双链**（`plugin.*`/`track.addPlugin` 的 `chain` 参数 `"pre"`/`"post"`，`plugin.list` 返回两条链并带 `chain` 字段；master 总线经 `trackId:-1` 寻址、不在 `track.list` 中）、`project.getLoadStatus`（后台片段音频/插件实例化状态，`fullyLoaded` 含 `pendingClips` 与 `pendingPlugins`，AI 轮询等待后再开始混音）；**RPC 同步修改方法自动进入撤销栈**（track/clip/plugin 编辑、发送音量静音、BPM/拍号/循环区），异步（automation 更改类）与导航/工程/设备类不进栈。新增/修改 RPC 方法必须先在该文档定案契约再实现
- 工程管理：**工程目录模式**——新建对话框（`NewProjectDialog`：名称/位置/采样率 44.1·48·88.2·96k/位深 16·24·32/拷贝策略）确认后创建 `Name/` 目录（`Name.mxp` + `Audio/` **原始素材副本** + `Cache/` SRC 缓存 + `Peak/` 波形峰值缓存）并立即保存；`.mxp` v1.1 保存/加载（含 loop/拍号/片段淡化、根属性 `sampleRate`/`bitDepth`/`copyAudioOnImport` 元数据、clip 相对路径——工程目录内相对、外部引用绝对）、基于整工程快照的 Undo/Redo（60 步）、未保存提示（自定义 ChromeWindow 消息对话框，经 `MessageDialog::showYesNoCancel`）、音频导入（菜单 + 拖放 + `clip.import`：按拷贝策略拷原件 → **SRC 到播放采样率**——4 点 Lagrange 离线转换 + Cache 命中免转；波形峰值缓存同步读/写——`Peak/<hash>@<率>.pk`（三级 min/max 金字塔），命中免算，编排视图绘制直接使用；**编排视图拖放**：**拖入即显示半透明骨架预览**（每文件一个、随鼠标实时移动、位置 = 实际落点，超出轨道数以 accent 显示将新建轨道位置，编组轨红色拒绝框——与落点解析共用 `dropTargetLanes`）；放下后立即放置**骨架 clip**（无波形、旋转加载图标、长度按文件头估算，`Clip::loading` 瞬态字段不落盘）——拷贝 + SRC 移入**4 个后台 worker 并行执行**（`ProjectManager` 导入队列 + `Track::setClipData` 换入，失败移除骨架，UI 不卡顿；**工程打开与撤销/重做恢复的片段同样先放骨架、由该队列后台并行加载**——存档长度经 `Clip::lengthFromProject` 保持权威，消息线程不被音频 I/O 阻塞）；无音轨区域（含无轨道/末轨之下/标尺）先自动新建音轨再导入，**新建轨道以首个落轨文件的文件名命名**，多文件按音轨顺序顺延分轨——跳过编组轨、现存轨不够自动补建，全部落在鼠标位置同一时间点；拖到编组轨上拒绝导入；**新建轨道默认随机取预设色板颜色**（`TrackColor::getPresetPalette`，可经 ColorPicker 修改，工程加载恢复存档色））、**Close Project**（Ctrl+W）、导出对话框（`ExportDialog`：范围 全工程/循环区、位深 16/24/32、采样率，默认 `<工程目录>/Export/`）、**新建/加载工程自动切换设备采样率**（`setAudioDeviceSetup`，失败仅记日志——clip 仍按实际设备率 SRC，播放速度正确）；新建/打开/导出自动停止传输
- UI：**整体视觉遵循设计语言，全部 token 集中在 `MixotypeLookAndFeel`**（深色三层背景 + 主题色 `accentColour` `#6C5CE7` 改一处即换主题，辅助色计算派生）：**启动开屏页**（`StartupSequence`：音频设备→引擎→插件扫描，完成或超时后进入主界面）、**双状态主界面**（无工程时仅菜单栏 + **欢迎页**——左上角产品图标（logo.png，105×105）+ 40px 大标题英文问候语（"Good morning/afternoon/evening, \<用户名\>"）+ 两行居中 New/Open Project 按钮，见 UiDesign.md §8.7；新建/打开工程进入有工程状态，Close Project 回到欢迎页。状态切换经 `ProjectManager::isProjectOpen()` + `MainContent::updateLayoutForProjectState`，无工程时依赖工程的菜单项/快捷键禁用、窗口标题仅 "Mixotype"，见 UiDesign.md §6.2b）；**exe 平台图标**（任务栏/原生标题栏/资源管理器）经 CMake `ICON_BIG` 配置期生成嵌入（见 §6.4）、主界面布局（菜单栏 28px / **工具栏 36px（JUCE `juce::Toolbar` 标准体系：`ToolBarFactory` 模块注册 + 时间轴设置模块 `TimeAxisModule`，右键打开定制对话框——模块拖拽重排/单独显示隐藏/恢复默认）** / 轨道列表 220px 可拖 160–400 / 编排视图拉伸 / 插件浏览器 300px 可拖 180–500 / 混音台 360px 可拖 300–800 / 走带栏 52px 单行居中（纯图形方形播放按钮 + BPM 合并控件，底色微亮区分；**右缘两个面板开关按钮**——混音台/插件浏览器显示切换，面板打开按钮 accent 高亮，见 UiDesign.md §6.9）；窗口最小 960×600、默认 1280×800）、编排视图（片段编辑、自动化包络线编辑、循环区、文件拖放导入）、混音台（固定 94px 轨道条、**通道条间 1px 分隔线**（条间空隙居中，空白区不画，见 UiDesign.md §6.6）、insert/send 分割条、效果器右键菜单、双击改名、**电平表在推子左侧**（12px 列、高度随推子区），**推子为 2px 细白线 + 20×14 大滑块**（滑动不着色）；**电平表/推子/自动化包络线均为 dB 对数刻度**（`Utils/GainConversions.h`：电平表 0 dBFS 顶端、-60 dBFS 底端、常用区段 0~-30 dBFS 占顶部 75%、顶部 20% 覆盖 0~-12 dBFS；**计量为窗口 RMS**（`Utils/LevelDetector.h`，20ms 检测窗口），响应灵敏无抖动；推子 +6 dB 顶端、0 dB 在行程 3/4 处、底端 -∞，`gainToNormalized`/`normalizedToGain` 精确互逆；自动化曲线值 0.5=0 dB，见 UiDesign.md §8.1/§8.2）；**Master 通道条与普通条统一**——INSERT/POST-FADER 双效果链插槽（POST 与 Send 同位、可拖拽分割条）、M/S、Pan，仅名称区 accent 标识）、插件浏览器（三模式+搜索）、全局快捷键（Space、Ctrl+S/O/N/W、Ctrl+Z/Y、Home/End）、**独立窗体为自定义风格 ChromeWindow**（音频设置弹窗/**新建工程对话框/导出对话框/消息对话框/删除自动化曲线窗口**：非原生标题栏——最左侧产品图标 + 主题色 "Mixotype" 品牌字 + 关闭按钮，拖动标题栏移动，纯 JUCE 无平台代码，见 UiDesign.md §5.13/§8.5；弹窗内容字号 15px（消息正文/列表；表单页 16px，见 UiDesign.md §8.8），标题栏品牌字 14px 不变）、**插件编辑器为真实顶层窗口 PluginWindow**（§5.13b：ChromeWindowBase 家族 DocumentWindow 子类——24px 窄标题栏（主题色 "Mixotype" 品牌字 + `Insert - 插件名`，无产品图标）+ 关闭按钮 + 标题栏拖动 + 边框缩放；**始终置顶**（`setAlwaysOnTop`）；**不进任务栏**（peer 不带 `windowAppearsOnTaskbar` 标志：Windows 工具窗口 / X11 SKIP_TASKBAR）；**未处理按键转发主窗体**——插件界面聚焦时全局快捷键（Space、Ctrl+S/O/N/Z/Y、Home/End）照常生效，主流 DAW 交互惯例；内容 resizeToFit 跟随插件 UI 尺寸）、**混音台可弹出为浮动窗口 MixerWindow**（§5.13c：标题行右上无背景弹出按钮 → 24px 窄标题栏窗口 "Mixer"——右侧自右向左：关闭（隐藏混音台）/ 最大化-还原 / 左下箭头停靠按钮；始终置顶、不进任务栏、未处理按键转发主窗体，行为与 PluginWindow 同族；左下箭头停靠回底部栏（高度取窗口最后高度钳制 300–800px），关闭按钮隐藏混音台面板（同走带栏开关的关闭行为，重新显示经走带栏开关），面板状态保留；通道条装在水平滚动视口，master 固定右侧）；全 UI 字号七档 13/14/15/16/18/20/40px。全部视觉/控件规格见 `UiDesign.md`
- **删除闭环**：轨道/效果器/发送/自动化曲线的删除入口覆盖各处右键菜单（见 UiDesign.md）；删除/移动插件、删除发送、删除轨道时自动清理对应自动化曲线数据与启用状态（曲线数据经命令队列在音频线程清理，见架构文档 §4.5）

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
