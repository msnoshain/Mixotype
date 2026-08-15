# Mixotype DAW — 架构与关键技术文档

> **面向接手开发的 agent**：本文档描述**实际实现**，是代码的权威说明。
> 配套文档：产品介绍见 [ProductIntroduction.md](ProductIntroduction.md)；RPC 控制接口（设计与使用手册，含方法注册表架构）见 [ControlApi.md](ControlApi.md)；工程文件格式见 [ProjectFileFormat.md](ProjectFileFormat.md)。

---

## 目录

1. [项目速览](#1-项目速览)
2. [代码组织架构](#2-代码组织架构)
3. [线程模型](#3-线程模型)
4. [关键技术实现](#4-关键技术实现)
5. [修改代码必须遵守的红线](#5-修改代码必须遵守的红线)
6. [已知限制与后续工作建议](#6-已知限制与后续工作建议)
7. [验证清单](#7-验证清单)
8. [附录：开发环境配置](#8-附录开发环境配置)

---

## 1. 项目速览

Mixotype 是一个面向 AI 自动混音研究的数字音频工作站（DAW）。AI agent 通过 TCP 上的 JSON-RPC 接口实时控制混音过程，可读取音频监听数据，最终由人工在图形界面中细调。技术栈：**C++17 + JUCE 9 + CMake**，Windows（MSVC / Visual Studio 2026）为主要平台。

### 1.1 核心能力

- **音频引擎**：多轨混音（`AudioProcessorGraph`）；片段播放（淡入淡出/曲线形状/增益/静音/反向/分割/交叉淡化/增益包络/时间伸缩/移调）；**轨道工作模式（单声道/立体声）**——音频轨的 `WorkingMode` 决定片段输出如何进入效果链与发送：立体声轨把单声道片段复制到双声道，单声道轨把立体声片段 `(L+R)/2` 下混后复制到双声道（`Track::renderClips` 内转换，原始音频永不修改）；**单声道轨的声像为等功率放置**（cos/sin 增益把 mono 信号摆进立体声场，`TrackBaseNode` 内平滑），立体声轨维持 balance 语义（JUCE `dsp::Panner`，中心 0dB 无凹陷、硬声像 -∞）；**两种法则中心响度差 3dB（等功率中心 -3dB/声道 vs balance 中心 0dB），切换工作模式时中心声像响度随之跳变**；右键菜单创建轨道默认立体声、拖入音频新建轨道按文件声道数定模式、轨道头/混音台按钮可切换（audio 轨专有；group/FX/midi 恒立体声总线）；音量/声像/静音/独奏（全局 solo 生效，**独奏沿路由链传播**——被独奏轨的输出链保持可听，手动独奏编组轨激活其整棵子树）；自动化曲线（轨道音量/声像/静音、插件参数、发送音量/声像/静音）；循环播放（loop 回绕：**仅当播放头实际穿越 loopEnd 时回绕到 loopStart**——起点手动定位在 loopEnd 之后不被拉回，起点在 loopStart 之前则播入范围后被捕获）；**播放到达时间轴末端（工程时长+1 分钟，音频线程从不可变快照推导）自动停止**；延迟补偿（图内置）；离线渲染导出 WAV。**编组轨道、FX 轨与音频路由**：`Track::Type::Group`/`Type::FX` 不承载片段、仅作路由目标；每轨输出/发送可路由到任一编组轨道、FX 轨或 master/`<None>`；**发送**在插件链之后、推子之前取信号复制到其他总线，经 `SendBaseNode` 应用**每发送独立音量/声像/静音**；图自动求和与拓扑排序
- **插件宿主**：VST3 扫描（子进程 + 缓存 + 黑名单）、加载、参数读写、旁路、链内排序（上移/下移菜单 + 混音台插槽拖拽重排——`reorderPluginOnTrack`/`reorderPostFaderPluginOnTrack` 绝对目标位、单次拓扑更新、自动化参数与曲线跟随实例）、**插槽右键菜单参数复制/粘贴**（同一效果器参数迁移：复制实例全部参数值，粘贴到同插件 id 的另一实例，一次撤销动作，见 UiDesign.md §5.9）、浮动编辑器窗口
- **Control API**：JSON-RPC 2.0 over TCP（端口 9832），9 个方法域 80 个方法覆盖全部功能（含 loop/拍号、`history.*` 撤销、`clip.*` 片段域、`project.getLoadStatus` 后台加载状态查询、`track.setMode` 工作模式切换）；方法注册表分发（见 §4.8）；**RPC 同步修改自动进共享撤销栈**（方法内包 `ProjectManager::UndoScope`，异步 automation 除外）；发送音量/声像/静音经 `Track::setSendVolume/setSendPan/setSendMute` 写 SendEntry 堆原子（与自动化快照同一原子，见 §4.5）
- **音频监听**：lock-free 环形缓冲，AI 进程可实时读取主输出
- **工程管理**：**工程目录模式**（`Name/Name.mxp` + `Audio/` 原始素材副本 + `Cache/` SRC 缓存）保存/加载（含 loop/拍号/片段淡化）、**基于快照的 Undo/Redo**、未保存提示、音频导入（**自动 SRC 到播放采样率**；拖放导入为**骨架 clip + 后台 worker 并行加载**，见 §4.3）/导出（范围/位深/采样率可选）、**新建工程对话框**（采样率/位深/拷贝策略）与**自动设备采样率切换**；**Project 菜单**（工程设置直达 Preferences 的 Projects 页；**清理缓存**——预览并删除 `Audio/Cache/Peak` 中未被当前工程状态与 undo/redo 快照引用的文件，见 §4.11）
- **UI**（结构概览；全部视觉/控件规格以 [UiDesign.md](UiDesign.md) 为唯一权威）：深色主题，**全部颜色/字体/间距/布局 token 集中在 `MixotypeLookAndFeel`**——主题色改 `accentColour` 一处即整体换主题（辅助色计算派生，UiDesign.md §9.4）；主界面分区与各面板规格见 UiDesign.md §6。独立窗体为自定义风格 ChromeWindow 家族（非原生标题栏 DocumentWindow：偏好设置/新建工程/导出/消息对话框/删除自动化曲线窗口），插件编辑器与混音台浮动窗口为真实顶层窗口 PluginWindow/MixerWindow（始终置顶、不进任务栏、未处理按键转发主窗体），进度对话框 ProgressDialog 为无关闭按钮的模态变体（工程打开加载插件/导出时显示进度），规格见 UiDesign.md §5.13/§5.13b/§5.13c/§5.13d。全 UI 使用 MiSans 字体、产品图标 `logo.png` 双通道分发（exe 平台图标经 CMake `ICON_BIG` 配置期生成 + UI 绘制用运行目录副本惰性加载），均为运行目录资源文件、缺失回退，见 UiDesign.md §3.1/§7.4。核心交互：启动开屏页（`StartupSequence` 状态机：音频设备→引擎→插件扫描）、双状态主界面（欢迎页/DAW 面板）、编排视图（片段编辑、自动化包络线编辑、循环区——标尺拖选、边界线单独拖拽调整，受 Snap 吸附、文件拖放导入——骨架 clip 异步加载）、**底部缩放条横跨整窗宽度**（全局 M/S 总开关——静音/独奏挂起-恢复 + 轨道高度预设下拉框 + 时间轴 zoom 滑块 + 横向滚动条，实现为 `ArrangementBottomBar`）、混音台（固定 94px 轨道条、insert/send 分割条）、轨道列表、插件浏览器、走带栏（Loop 按钮仅在有循环范围时可用，点击切换激活状态）、**轨道类型图标**（Audio/Group/FX 各配 Path 图标，UiHelpers 共享绘制，见 UiDesign.md §7.5：轨道列表行名称前 + 混音台条名称上方）、**轨道工作模式切换**（audio 轨的 M/S 行第三按钮——单圆环/双圆环 mono/stereo，轨道列表与混音台同源同规格，30Hz 引擎投影；立体声片段波形上下分声道（只看片段自身声道数，见 UiDesign.md §8.1）、电平表按轨道模式左右分条，见 UiDesign.md §8.2）、全局快捷键

### 1.2 构建

构建命令（含 Linux）与产物路径见 [Agents.md](Agents.md) §5（工作手册）；CMake 参数说明见 [附录 §8.2](#82-cmake-使用方式)，完整工具链见 [§8.1](#81-工具链)。

### 1.3 持久化文件

**所有持久化文件位于程序目录**（应用完全便携）：

```
<exe目录>/
├── MiSans-Regular.ttf           # UI 字体资源（构建时复制，缺失回退系统字体，见 §1.1）
├── MiSans-Bold.ttf              # UI 字体资源（同上）
├── logo.png                     # 产品图标（构建时复制；UI 绘制用——ChromeWindow 标题栏/欢迎页经 getAppIcon 惰性读取；exe 自身的平台图标来自 ICON_BIG 生成的资源，与此文件无关）
├── plugin-list.xml              # 插件扫描缓存（子进程写入，主进程读取）
├── plugin-scan-deadman.txt      # 扫描崩溃插件黑名单（dead man's pedal）
├── logs/                        # 运行日志（保留最近 5 个）
└── crashes/                     # 崩溃报告 .txt + minidump .dmp
```

仓库根目录另有 `tools/svg2juce.py`（SVG → JUCE Path 转译脚本，图标交付工具；不入构建、无第三方依赖，见 UiDesign.md §7/§7.5）。

---

## 2. 代码组织架构

### 2.1 目录结构

```
src/
├── App/                          # 应用入口与工程管理
│   ├── Main.cpp                  # 入口；静态安装 CrashHandler（最早时机）
│   ├── MixotypeApplication.h/cpp # JUCEApplication：装配全部组件（成员即依赖图）
│   ├── StartupSequence.h/cpp     # 启动状态机：音频设备→引擎→插件扫描（Timer 驱动，开屏页进度）
│   └── ProjectManager.h/cpp      # 工程目录模式（Name.mxp + Audio/ 原件副本 + Cache/ SRC 缓存 + Peak/ 波形峰值缓存）、save/load/new/close（采样率/位深/拷贝策略元数据；closeProject 进入无工程状态）、isProjectOpen、导入（拷贝+SRC+峰值）、导出（范围/位深/采样率）、设备采样率自动切换、时长计算
├── Assets/                       # 自产资源（非第三方；新增自产资源放此处）
│   ├── logo.png                  # 产品图标 1024×1024（CMake ICON_BIG 配置期生成平台图标——Windows icon.ico 嵌入 exe / macOS .icns；构建时 POST_BUILD 拷贝到 exe 目录供 UI 惰性加载）
│   └── svg_icon/                 # 轨道类型图标 SVG 源件（audio/fx/group，Tabler outline；转译为 JUCE Path 入库 UiHelpers，仅作交付源件、非运行时资源，见 UiDesign.md §7.5）
├── Audio/                        # 音频引擎核心
│   ├── Engine.h                  # 引擎类定义（全部成员与声明）
│   ├── Engine.cpp                # 生命周期、传输、命令队列、音频回调、离线渲染、延迟回收、自动化应用
│   ├── EngineTrackManagement.cpp # 轨道/发送/插件/片段管理（控制线程 API，改动后触发图重建）
│   ├── EngineGraph.cpp           # 图构建：快照发布、拓扑更新、节点连线、路由环检测
│   ├── Track.h/cpp               # 轨道：参数/颜色/片段/插件链（推子前+推子后）/发送列表（控制线程持有）
│   ├── AutomationSystem.h/cpp    # 自动化曲线存储与插值
│   ├── TrackProcessor.h          # Track 的图包装节点（含播放位置指针，片段混音）
│   ├── TrackBaseNode.h           # 每轨推子节点：volume/pan + 输出电平表（窗口 RMS 计量，推子后插件链在其后取信号）
│   ├── PluginProcessorNode.h     # 插件实例的图包装节点（含旁路标志指针）
│   └── SendBaseNode.h           # 每发送增益/声像/静音节点（读 SendEntry 原子，平滑增益/声像）
├── PluginHost/                   # 插件扫描与实例化
│   ├── PluginScanner.h/cpp       # 插件发现：子进程扫描 + XML 缓存 + 黑名单
│   ├── PluginFactory.h/cpp       # 插件实例化（按路径/ID/描述）
│   └── ScanProtector.cpp         # SEH 保护的扫描入口（子进程内）
├── ControlAPI/                   # AI 控制层
│   ├── JsonRpcServer.h/cpp       # TCP 服务器：逐行 JSON-RPC 2.0
│   ├── CommandDispatcher.h/cpp   # 注册表分发：查找方法→契约校验→执行→错误信封（串行化）
│   ├── RpcMethod.h               # 方法抽象基类 + RpcError 异常 + ParamSchema 参数契约 + -32000 系领域错误码
│   ├── Params.h/cpp              # 类型安全参数解析器（validateParams 按契约校验）
│   ├── MethodRegistry.h          # 方法名 → RpcMethod 注册表（构造时注册，重复注册断言）
│   ├── ExecutionContext.h/cpp    # 依赖注入（Engine/PluginFactory/ProjectManager/设备/监听）+ requireTrack 等资源助手
│   ├── Methods.h                 # 各域注册函数声明
│   ├── methods/                  # 按域分组的方法实现（每方法一个 RpcMethod 子类 + 注册一行；9 域 92 方法）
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
│   ├── UiHelpers.h               # 共享 UI 辅助：菜单跟随鼠标锚点、清整条自动化曲线、自动化参数 UI 显示名翻译（translateAutomationParamName）
│   ├── TextRefreshable.h         # 语言切换刷新接口（refreshTexts 虚接口 + refreshAllTexts 全窗口走查；长驻组件实现接口重设静态文本，见 I18n.md）
│   ├── Common/                   # 公用控件（跨域通用组件放此处）
│   │   ├── ToolBarFactory.h/cpp  # 工具栏模块工厂（juce::ToolbarItemFactory 子类：模块注册表 + createItem + 自绘模块分隔条 ToolbarModuleSeparator，见 §1.1）
│   │   ├── TimeAxisModule.h/cpp  # 时间轴设置模块（juce::ToolbarItemComponent 子类：拍号/Snap Precision/Snap Mode/Follow，30Hz 轮询引擎）
│   │   └── ClipToolbarModule.h/cpp  # 片段工具栏模块（ToolModule 三键鼠标工具切换 Select/Pan/Split；ClipProcessModule 五按钮：归一化/反向/伸缩/移调/交叉淡化；图标按钮 24×24、30Hz 投影状态）
│   ├── Windows/                  # 独立窗体
│   │   ├── ChromeWindowBase.h/cpp # 自定义风格窗体共享行为基类：非原生标题栏 DocumentWindow（标题栏拖动协调 + 关闭按钮常驻可用 + 自绘 1px 边框；纯 JUCE，规格 UiDesign.md §5.13）
│   │   ├── ChromeWindow.h/cpp    # 自定义风格窗体：26px 细标题栏 + 产品图标 + 品牌字 + 关闭按钮（ChromeWindowBase 子类，规格 UiDesign.md §5.13）
│   │   ├── PluginWindow.h/cpp    # 插件编辑器窗口（ChromeWindowBase 子类：24px 标题栏——Mixotype 品牌字 + "Insert - 插件名"（无产品图标）+ 关闭按钮；始终置顶、不进任务栏；未处理按键转发主窗体，规格 UiDesign.md §5.13b）
│   │   ├── MixerWindow.h/cpp     # 混音台浮动窗口（ChromeWindowBase 子类：24px 标题栏 "Mixer" + 关闭（隐藏）/最大化还原/左下箭头停靠按钮；始终置顶、不进任务栏；未处理按键转发主窗体；停靠 MixerPanel 重挂载为内容，规格 UiDesign.md §5.13c）
│   │   ├── StartupWindow.h/cpp   # 启动开屏页（控制台文本显示，启动序列逐行输出）
│   │   ├── PreferencesWindow.h/cpp  # 偏好设置弹窗（ChromeWindow 子类：左侧 tab 列表 + 页面区；Audio 页复用 AudioSettingsPanel，General/Projects/Plugins 页经 AppSettings 持久化；General 页语言下拉框由 I18n 驱动，切换立即生效）
│   │   ├── AudioSettingsPanel.h/cpp # 音频设备设置表单（Preferences 弹窗的 Audio 页）
│   │   ├── NewProjectDialog.h/cpp # 新建工程对话框（名称/位置/采样率/位深/拷贝策略；确认后创建工程目录并保存空工程）
│   │   ├── MessageDialog.h/cpp    # 自定义消息弹窗（ChromeWindow 子类：OK / Yes-No-Cancel，模态自销毁，规格 UiDesign.md §8.5）
│   │   ├── WelcomePage.h/cpp      # 欢迎页（无工程状态）：左上角 105×105 产品图标（logo.png）+ 40px 大标题英文问候语（同行、间距 32px）+ 两行居中 New/Open Project 按钮（见 UiDesign.md §8.7）
│   │   └── ExportDialog.h/cpp    # 导出对话框（输出路径/范围/位深/采样率，默认 工程目录/Export/）
│   ├── Arrangement/              # 编排视图
│   │   ├── ArrangementView.h/cpp # 类定义 + 核心：生命周期、布局、几何、滚动条、缩放、paint 入口
│   │   ├── ArrangementBottomBar.h/cpp # 底部缩放条（全窗宽，MainContent 布局）：全局 M/S 总开关 + 轨道高度预设下拉框 + 时间轴 zoom 滑块 + 横向滚动条；视图驱动其滚动条、30Hz 投影控件状态
│   │   ├── ArrangementViewRendering.cpp   # 内容绘制：标尺/lane/clip/波形/包络线/循环区
│   │   ├── ArrangementViewEditing.cpp     # 交互：鼠标/键盘/文件拖放、clip 编辑、值编辑窗口、文件导入
│   │   ├── ArrangementViewAutomationEditing.cpp # 自动化曲线编辑（加点/拖点/删点）
│   │   └── AutomationParamPicker.h/cpp # 自动化参数选择树（基础/插入/发送 三类，CallOutBox 弹出）
│   ├── Mixer/                    # 混音台
│   │   ├── MixerPanel.h/cpp      # 面板级：布局（轨道条水平滚动视口 + master 固定右侧）、timer 同步、插件编辑器窗口、发送菜单、插件拖放、标题行弹出/关闭按钮（关闭与走带栏开关同路径，UiDesign.md §6.6）
│   │   ├── MixerStrips.cpp       # TrackStrip/MasterStrip：构建、布局、引擎状态同步、FX 菜单
│   │   └── MixerStripComponents.cpp # 槽位组件：insert/send 槽、加号按钮、分割条与拖拽
│   ├── TrackList/                # 左侧轨道列表
│   │   ├── TrackPanel.h/cpp      # 轨道列表（悬浮表头：行与 lane 对齐、垂直滚动同步、rowsHost 容器裁剪滑出行；分级显示轨道头：名称 + 类型图标凹槽永远显示 / M-S toggle（与混音台绑定引擎 mute/solo）行高 <68px 隐藏 / 自动化下拉框 + 加号按钮行高 <100px 隐藏；行间 border 拖拽逐轨调高）
│   │   └── ColorPicker.h/cpp     # 轨道颜色选择
│   ├── Browser/                  # 插件浏览器
│   │   └── PluginBrowser.h/cpp   # 插件浏览器（三模式 + 搜索）
│   └── Transport/                # 走带栏
│       └── TransportBar.h/cpp    # 走带栏：播放控制（纯图形方形按钮）+ BPM 合并控件 + 位置 + 面板开关（混音台/插件浏览器显示切换，右缘固定）
└── Utils/                        # 通用工具
    ├── AudioCommandQueue.h       # lock-free 命令队列（规格 S6）
    ├── RingBuffer.h              # SPSC lock-free 环形缓冲
    ├── AudioFileUtils.h/cpp      # 音频文件加载（共享；SRC 到目标采样率——4 点 Lagrange；Cache 读写——源路径+大小+mtime 哈希命名；波形峰值缓存读取/生成 Peak/<hash>@<rate>.pk）
    ├── ClipPeaks.h/cpp           # 波形绘制峰值金字塔（三级**逐声道** min/max 块 256/4096/65536 采样，声道主序交错存储，磁盘持久化 v2；编排视图按缩放选层级，每像素列 1-16 块读取——立体声拆分显示 L/R 半区各自取声道数据，单声道视图跨声道聚合）
    ├── TimeStretch.h/cpp         # 离线时间伸缩（WSOLA 重叠相加 + 相似性搜索，变速不变调；片段内容处理烘焙用）
    ├── PitchShift.h/cpp          # 离线移调（时间伸缩 + Lagrange 重采样，变调不变速；复用 TimeStretch）
    ├── TrackColor.h/cpp          # HSL 轨道配色派生
    ├── TrackListSync.h           # 轨道列表同步辅助（TrackPanel 行与 MixerPanel 条共用，对比 UI 项与引擎轨道列表）
    ├── AppDirectory.h            # 程序目录解析（getAppDirectory 模式；AppLogger/PluginScanner 共享）
    ├── AppSettings.h/cpp         # 应用偏好设置（preferences.xml 惰性加载/即时保存：General 语言·主题色·明暗、Plugins 扫描路径；Preferences 弹窗读写，扫描子进程启动时读。语言默认值首次启动跟随系统（I18n::systemDefaultLanguage）。工程级设置（采样率/位深/时长）不在此处——随工程存 .mxp）
    ├── I18n.h/cpp                # UI 国际化：lang/ 目录扫描（availableLanguages）、翻译表安装（applyLanguage → LocalisedStrings::setCurrentMappings）、系统语言默认检测。规范见 I18n.md
    ├── AppLogger.h/cpp           # 文件日志（轮转）
    ├── GainConversions.h         # dB 对数刻度转换（推子/电平表/自动化共用）
    ├── LevelDetector.h           # 电平表窗口 RMS 检测（逐 block 逐声道，实时安全；算法见 §4.1）
    └── CrashHandler.h/cpp        # 纯 Win32 崩溃捕获（minidump+符号栈）
```

### 2.2 运行时依赖关系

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

### 2.3 数据流

```
AI agent ──JSON-RPC──► JsonRpcServer ──► CommandDispatcher
                                          ├─ 读/写 Engine（engineLock 串行）
                                          ├─ 自动化写 → AudioCommandQueue（lock-free）
                                          └─ 工程操作 → ProjectManager
音频设备 ◄──AudioDeviceManager──► Engine::audioDeviceIOCallbackWithContext
              └─ 每 block：drain 命令队列 → updateAutomation（仅播放）→ graph.processBlock
                 → 电平表计量；播放时 → 输出到设备 + 写入 AudioMonitor 环形缓冲
                 （停止时图仍处理以保持电平表实时——片段与设备输出静音，见 §4.5）
```

---

## 3. 线程模型

**改动前必读**。本章描述三类线程的职责边界与共享数据的保护方式，是全部并发代码的基石。

### 3.1 三类线程

| 线程 | 职责 | 禁止 |
|------|------|------|
| **音频线程** | 设备回调：drain 队列、应用自动化、graph.processBlock、写监听 | **禁锁、禁分配、禁 I/O**（唯一例外见 §4.5） |
| **消息线程** | UI、JUCE timer、graph 拓扑更新、插件编辑器 | 无特别限制，但不得阻塞过久 |
| **RPC 线程**（每客户端） | JSON-RPC 处理 | 不得直接改 graph 拓扑（见 §4.1） |

### 3.2 共享数据保护方式总表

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

### 3.3 锁顺序（防死锁）

- 统一顺序：`commandLock → engineLock → controlLock`
- **禁止**在持有 engineLock 时等待消息线程（互等会死锁，见 §4.1）
- 音频线程从不持任何互斥锁（SpinLock try-lock 除外）

---

## 4. 关键技术实现

### 4.1 AudioProcessorGraph 托管与拓扑更新

**图拓扑**（`Engine::rebuildGraph`）：

```
TrackProcessor(轨道1) → PreFaderPlugin₁ → ... → PreFaderPluginₙ ─┬→ TrackBaseNode(推子) → PostFaderPlugin₁ → ... → PostFaderPluginₙ → 输出目标
TrackProcessor(轨道2) → ...                                       ├─┬───────────────────────► master
TrackProcessor(编组轨道G) → PreFaderPlugin₁ → ...                  │ │  发送（插件后、推子前取信号）
     ▲ 子轨输出/发送连到编组轨道输入（图自动求和）                  └─┴─► 编组轨道 / master
```

构建为两遍：先为全部轨道创建 `TrackProcessor` 节点与 `TrackBaseNode`（推子）节点（各自存入 `trackId → node` 映射），再按序连线。每轨的链为 `TrackProcessor → 推子前插件链 → 发送分支（pre-fader 复制）→ TrackBaseNode（volume/pan/电平表）→ 推子后插件链 → 输出目标`：

- **输入**：**图中没有设备输入节点**——产品无录音/输入监听功能，设备输入不得进入混音。图是纯输出结构（仅 `outputNode`），所有轨道的输入通道未连接（JUCE 图对未连接输入清零），轨道信号只来自片段播放与其自身插件链；即使输入设备激活（Audio 设置页的输入电平表读取设备电平），输入信号也永远不会混入轨道或 master。编组/FX 轨道（`Type::Group`/`Type::FX`）同样无输入连接（音频仅来自路由/发送，不承载片段）。
- **发送**：从推子前插件链末端连接各 `sendTargets`（`-1`=master 或 group/FX 轨道）——**在推子之前**取信号，因此发送不受该轨音量/声像影响。
- **推子后插件链**（`Track::postFaderPlugins`）：位于 `TrackBaseNode` 之后、输出目标之前，处理推子后的信号（自动化 paramId 前缀 `"postfader:<i>:<p>"`，与推子前链的 `"plugin:<i>:<p>"` 区分）。普通轨道引擎已支持；UI 目前仅在 Master Strip 暴露 POST-FADER 插槽区。
- **输出**：`Track::outputTargetId` 原子（`-2`=`<None>` 不输出、`-1`=master、≥0=group/FX 轨道）。
- **独奏传播**（`Track::effectiveSolo`，音频线程每 block 从不可变快照计算后发布到各轨原子，免锁免分配）：任何轨道的独奏沿路由链传播——被独奏轨的输出目标（编组轨/FX 轨）及其上游各级视为独奏（保持可听）；**独奏也沿发送边传播**（发送目标 id 随自动化快照发布，音频线程免锁读取）：**仅 FX 轨跟随**——被独奏轨发送到的 FX 轨视为独奏（A 独奏时其发送到的 FX 轨 B 跟随独奏，B 的 S 灯随 A 点亮，FX 链在 A 独奏期间保持可听），FX 链互相发送时逐级跟随；被独奏轨发送到的**编组轨不参与**发送边传播（编组轨对 solo 透明，不影响可听性）。**手动独奏编组轨**（非 master）激活其全部子轨（编组轨不承载片段，子轨是其唯一输入）。**FX 轨不可手动独奏**（`Track::setSolo` 对 FX 型忽略；其输入全部来自其他轨道的发送，独奏会静音其来源而使其自身无信号）——UI 禁用按钮、RPC 静默忽略、音频线程独奏计算跳过其标志（三重防御，标志恒为 false）。音频静音判定（`Track::processBlock`）：普通轨道与 FX 轨为 `muted || (anySolo && !effectiveSolo)`，编组轨透明、仅查自身 mute。master 独奏标志不参与传播（装饰性）。
- **推子节点**（`TrackBaseNode.h`）：`volume`/`pan` 由原子读入 dsp::Gain/Panner，并写 `outputPeakL/R` 电平表（窗口 RMS——`LevelDetector.h` 逐 block 逐声道 RMS + 20ms 单极点平滑，非瞬时峰值）——自动化曲线仍写入轨道原子，经推子节点生效。**音量增益无平滑**（`dsp::Gain` 默认 ramp 时长为 0：每 block 读一次目标、block 内恒定）；自动化按 block 更新目标（§4.5），block 级阶梯在快速音量自动化下可闻（zipper，512/44.1k 下 11.6ms 量级），发送音量经 `SendBaseNode` 同手法。**声像两侧均有平滑**：`dsp::Panner` 内置 50ms 斜坡、单声道轨放置增益 `monoPanGainL/R` 为 20ms 斜坡，快速声像自动化不产生咔嗒。**立体声轨 pan 为 balance 语义**（`dsp::Panner` 默认 `balanced` 规则）：强侧恒 0dB、弱侧线性衰减至 -∞，中心双声道 0dB（无中心凹陷）——对立体声信号不移动能量、只衰减弱侧。**单声道轨的 pan 不走 dsp::Panner**（其两声道携带同一 mono 信号，balance 无效果）：使用等功率放置（`monoPanGainL/R` 平滑 cos/sin 增益，pan=-1 全左、+1 全右、0 双声道等幅 √2/2、每声道 -3dB）——两种法则中心响度差 3dB（balance 中心 0dB vs 等功率中心 -3dB/声道），切换工作模式时中心声像响度随之跳变；**工作模式转换发生在片段渲染**（`Track::renderClips`，见 §4.3）——效果链与发送看到的是已转换的信号，推子节点只做声像放置。

**Master 总线即一条轨道**：`Engine::masterTrackId`（固定 `-1`，`Type::Group` 型轨道，`initialise()` 时创建、`clearAllTracks()` 保留并复位、不可删除、不出现在 `getAllTracks()`/RPC `track.list`）。其链路与普通轨同构：**所有路由到 `-1` 的轨道输出/发送接入 master 的 `TrackProcessor`（图自动求和）→ master 推子前插件 → master `TrackBaseNode`（volume/pan）→ master 推子后插件 → `outputNode`**。master 的 M/S/Pan/推子/插件链全部复用 Track 基础设施（撤销/自动化/序列化免费获得）；master 独奏标志不参与全局 solo 计算（编组轨语义，见 §3 音频线程回调中 `anySoloActive` 的计算跳过 `masterTrackId`）；master 主电平表由音频回调在输出缓冲上测量（含推子后插件后的最终信号，同为窗口 RMS 检测），非推子节点。

环检测（`wouldCreateRoutingCycle`）沿**输出边 ∪ 发送边** BFS，拒绝成环目标；`setTrackOutput`/`addSendToTrack`/`setSendTargetOnTrack` 共用。删除编组轨道时指向它的输出回退 master、发送被移除。

**通道路由**（`Engine::connectNodes`）：直接映射重叠通道；单声道源复制到双声道目标；立体声源→单声道目标时两通道求和（downmix）。

**关键约束——拓扑更新必须在消息线程**：JUCE 的 `AudioProcessorGraph` 内部有异步更新机制（`handleAsyncUpdate` 在消息线程遍历节点构建渲染序列签名）。从 RPC 线程直接调 `graph.addNode/clear` 会与它并发导致容器损坏、程序崩溃。因此：

- 所有 graph 变更经 `Engine::runTopologyUpdate(op)`：消息线程直接执行；其他线程 `callAsync` + 同步等待（5s 超时防御，等待状态在堆上——超时后消息线程仍能安全执行）。
- **不得在持有 engineLock 时等待**（消息线程的 timer 需要 engineLock，互等会死锁）。
- **`rebuildGraph` 进入时取 `engineLock`**：它遍历 `tracks` 与 `getPluginEntries`，与 RPC 线程持锁的向量修改互斥（`getTrack` 等访问器也取同一把锁，故 rebuildGraph 内部只能直接遍历向量、不得回调 getTrack）；音频线程从不取 engineLock，持锁重建不会卡住音频回调。
- 渲染序列交换（`RenderSequenceExchange`）保证：音频线程在 block 起始换入新序列，旧序列（含节点）由消息线程延迟回收——这是 §4.2 延迟回收模式的基础。
- **轨道+自动化快照发布**：`rebuildGraph` 起始调用 `rebuildTrackSnapshot`（消息线程），把轨道指针数组与**自动化目标快照**（每轨的插件参数指针/发送原子指针及预构建 paramId 字符串）一并原子发布。音频线程在 block 起始换入新快照与新渲染序列，二者保持同步；插件/发送变更（`addPlugin`/`addSend` 等）都会触发 rebuildGraph，快照随之刷新。
- **轨道重排**（`Engine::moveTrack`，轨道头拖拽）：仅改变 `tracks` 向量中用户轨道的顺序（master 固定不动），**unique_ptr 移出再移回、轨道对象全程存活**（音频线程快照仍引用它，无需延迟回收）——图形节点按 trackId 连接、处理顺序由连接拓扑排序决定，向量顺序不影响音频；一次 `rebuildGraph` 发布新顺序，轨道列表/编排视图 lane/混音台条随 30Hz 顺序检测重建，撤销与 `.mxp` 保存以文档顺序记录。

### 4.2 延迟回收（graveyard）模式——本项目最重要的模式

**为什么需要**：graph 的旧渲染序列在音频线程换出后仍被引用，其持有的节点（TrackProcessor/PluginProcessorNode）引用 Track 和插件实例。若控制线程立即销毁这些对象，音频线程可能仍在处理 → 悬垂崩溃。

**机制**：被移除的对象先进入"回收站"（graveyard），仅当**音频线程渲染块数**（`audioBlockCount`）超过移除时的计数 + 2 后，由消息线程的 100ms timer 统一销毁。

**实例**：

1. `Engine::graveyard` — 被删除的轨道（`removeTrack`/`clearAllTracks`）
2. `Engine::retiredTrackArrays` — 旧的轨道指针快照（`rebuildTrackSnapshot`；快照含自动化目标数组 `automationSnapshots`——插件参数指针与发送原子指针，随快照一起延迟销毁）
3. `Track::retiredClipLists` — 旧的 Clip 快照（`swapClipList`）
4. `Track::pluginGraveyard` + `bypassGraveyard` — 被移除的插件实例**及其旁路标志**（包装节点仍引用标志）
5. `Track::sendVolumeGraveyard` + `sendPanGraveyard` + `sendMuteGraveyard` — 被移除发送的音量/声像/静音原子（`SendBaseNode` 与自动化快照仍引用）

**必须遵守**：交换出的旧指针**一律进回收站延迟销毁，绝不立即 delete**——即使它就是控制侧当前副本。音频线程每 block 起始 load 一次指针并持续渲染整个 block；交换后立即删除旧指针会在音频线程处理中途造成 use-after-free 崩溃。即时删除只允许用于**从未发布给音频线程**的初始副本（如 `controlTrackArray` 首次交换前的空数组）。回收站统一由 `flushRetired` 在 block 计数超过阈值后销毁（阈值 = 交换时计数 + 2）。

### 4.3 Clip 模型（不可变快照 + 原子交换）

- `Clip`（路径/起始/长度/内容窗口起点 `sourceOffset`/电平/静音/反向/`shared_ptr<AudioBuffer>`）在控制线程创建并载入音频数据（磁盘 I/O 绝不在音频线程）。片段播放源音频的 `[sourceOffset, sourceOffset + length)` 窗口：`sourceOffset = 0` 为整文件片段；分割后半段与左边缘修剪推进该值，使内容与时间轴粘合（分割/修剪见下）。
- `ClipList` 是不可变快照：控制线程构建新列表 → `audioClips.exchange(newList)` 原子发布 → 旧列表进回收站。
- 音频线程每 block `load` 指针，只读遍历。
- **分割**（`Track::splitClip`）：一次快照交换把片段切成两段——两段拷贝自源 Clip（共享 samples/peaks `shared_ptr`，**音频数据零拷贝**），继承全部属性（增益/静音/反向/淡化形状/路径），仅淡化各自钳制到半段长度；**后半段的 `sourceOffset` 推进 `firstLen`**——内容窗口从切点延续，绝不重放源开头（音频线程 `renderClips` 与编排视图波形绘制共用同一窗口映射）；**增益包络在切点分割**：两半各保留切点同侧的点（后半段时间平移 `-firstLen`），切点处补一个携带包络插值值的边界点，斜坡跨分割无缝延续；分割点须严格位于片段内部（起点/终点上分割返回 -1）。RPC 契约 `clip.split` 返回后半段的新索引（= 原索引 + 1）。**左边缘修剪**（`Track::updateClip`）：右缘锚定、左缘右移时 `sourceOffset` 同步推进，音频保持粘合时间轴；反向手势（左缘左移、右缘仍锚定）把 `sourceOffset` 滚回同样距离——之前被隐藏的内容重新揭示，钳制在源起点（不低于 0），恢复到完整长度后无法继续向左拉伸。移动/右修剪不改变内容窗口。
- **交叉淡化**（`Track::createCrossfade`）：同一轨道两个**重叠**片段——较早者把 `fadeOut` 设为重叠长度、较晚者把 `fadeIn` 设为重叠长度（各钳制到半长）。渲染天然支持重叠（每个 clip 独立混合进轨道缓冲，重叠区两段各自的淡化曲线叠加即交叉淡化）；UI 右键菜单在存在重叠片段时显示 "Create Crossfade"。
- **归一化**（`Track::normalizeClip`）：峰值扫描（`AudioBuffer::getMagnitude`）→ 计算增益 → **复制并缩放**缓冲（源缓冲可能被 duplicate/split/paste 共享，原地修改会污染其他片段）→ 用 `ClipPeaks::fromBuffer` 重建波形峰值缓存。控制线程执行（持 controlLock），骨架片段（无音频）拒绝。
- **淡化曲线形状**（`Clip::fadeCurve`，0=线性 1=对数 2=指数 3=余弦）：`renderClips` 的淡化斜坡按形状计算增益（`t²` / `t(2-t)` / `(1-cos πt)/2`，音频线程零分配 lambda），两段淡化共用同一形状；编排视图淡化阴影斜边同步按曲线绘制。
- **增益包络**（`Clip::gainEnvelope`：按片段内相对时间升序的 `{time, gain}` 点列，0–2 增益；**增益调整开关 `Clip::gainEnvelopeEnabled`**——包络仅在开启时生效，关闭时点列保留但惰性：无增益变化、无绘制曲线、波形复原）：`renderClips` 把片段窗口按包络点切成段，每段用 `addFromWithRamp`（JUCE 9 无 AudioBuffer 重载，传源指针）线性斜坡应用 `level × 包络`；淡化段逐样本叠加包络（保证经过斜坡时包络精确）。包络随快照交换发布，音频线程只读零分配（`clipEnvelopeGainAt` 线性查找，头文件内联共享给 UI 波形缩放）。**开关联动**：开启且无点 → 播种平直 1.0 曲线（音量不变）；设置包络点自动开启；删除最后一个点自动关闭；Clear Envelope 清点并关闭；分割两半继承开关。UI：片段内画 accent 包络折线 + 点（仅开启时），**交互与轨道自动化曲线同构**（见 UiDesign.md §8.1）——双击仅在折线附近加点（关闭时双击本体 = 开启并加点）、拖点（时间钳制在邻居点间、不重排、拖拽示数 tip）、右键控制点弹出覆盖式文本框键入 dB 示数（Enter/失焦提交、一次撤销）、Delete/Backspace 删除悬停点、菜单 Gain Adjustment 开关 + Clear Envelope；波形振幅逐列乘包络值（显示随曲线变化，见 UiDesign.md §8.1）。
- **时间伸缩**（`Track::stretchClip` → `Utils/TimeStretch`，WSOLA）：离线、一次性的内容处理——Hann 窗 2048、跳步 512、相似性搜索（窗尾 256 样本互相关、±128 搜索、仅第一声道计算其余复用）后重叠相加并按窗权重归一化；结果烘焙进**新缓冲**（源缓冲可能被共享，绝不原地修改）并重建峰值缓存，**片段长度跟随伸缩后音频**。factor 0.25–4；撤销恢复原音频（快照引用源文件）。
- **移调**（`Track::pitchShiftClip` → `Utils/PitchShift`）：时间伸缩 2^(半音/12) 后再用 `LagrangeInterpolator` 重采样回原长度——时长变化互相抵消、只剩音高偏移（±1 八度）。与伸缩同样离线烘焙、撤销可恢复。
- **工作模式转换**（`Track::renderClips`，音频线程、零分配）：片段输出先按**轨道工作模式**（`WorkingMode` 原子）转换再进入效果链/发送——立体声轨：单声道片段复制到双声道（`srcCh = min(ch, 声道数-1)`）；单声道轨：立体声片段 `(L+R)/2` 下混（算术平均——反相源叠合会完全抵消，无相位处理或等功率补偿）后写入双声道（>2 声道片段保留前两声道，图的立体声约束）。转换逐样本发生在片段渲染处，**原始 `shared_ptr<AudioBuffer>` 永不修改**；淡入/淡出为线性斜坡（无等功率/曲线交叉淡化），与片段增益一同作用于转换后的信号。**片段静音**（`Clip::muted`）在渲染入口直接跳过（不产出样本）；**反向播放**（`Clip::reversed`）在源内反向读取：片段偏移 0 对应源末样本、片段尾对应源首样本，淡入淡出仍跟随片段边缘（fade-in 手柄在左上角）。
- UI/工程保存通过 `Track::getClips()`（controlLock 下拷贝）读取——**禁止**直接持有 ClipList 指针跨线程使用。
- **骨架 clip（拖放异步导入）**：`Clip::loading = true` 且 `samples == nullptr` 的 clip 是待加载骨架——拖放时立即入轨（编排视图画色块 + 旋转加载图标，长度按文件头估算），音频线程 `renderClips` 对空 samples 直接跳过。拖入过程中编排视图绘制**半透明骨架预览**（每文件一个、随鼠标移动、与实际落点一致——`ArrangementView::dropTargetLanes` 供预览与 `filesDropped` 共用；文件长度在 `fileDragEnter` 读头估算缓存，paint 不做 I/O；预览宽度裁剪到可视区域——超长文件 × 高缩放下的全宽虚线路径会卡死 UI）。拖放建多轨经 `Engine::addTracks` **批量创建、一次拓扑更新**（逐轨重建在 Debug 构建下会卡顿）；**新建轨道的名称与工作模式取落点文件**（`AudioFileUtils::getChannelCountOf` 读头取声道数：单声道文件 → mono 轨，其余 → 立体声轨；拖到既有轨不改变其模式）。真实导入（拷贝原件到 `Audio/` + SRC 到播放率）在 `ProjectManager` 的**4 个后台 worker**（`ImportLoader` 多实例，非音频线程，共享队列并行处理，单文件内部仍串行）执行，完成经 `MessageManager::callAsync` 回消息线程，用 `Track::setClipData`（`applyToClip`，仅当该 clip 仍为 loading 态时才换入，防撤销/重做/编辑覆盖）填上 samples/path/长度；加载失败则移除骨架。入队由 `ProjectManager::scanAndEnqueueLoadingClips` 完成（编排视图 30Hz timer 调用，按 trackId+clipIndex 去重，撤销/重做恢复的骨架也会被重新入队）。Cache/Peak 缓存写经 `AudioFileUtils` 内文件级锁串行化（并行 worker 处理同一源文件的多个 clip 时不得交错写坏缓存条目）。`loading` 是**瞬态字段**：不参与序列化与撤销快照（保存/恢复后均为 false）。未就绪片段数由 `ProjectManager::getPendingClipCount` 统计，供 `project.getLoadStatus` 查询（AI 等待全部就绪再开始工作）。菜单导入与 `clip.import` RPC 仍走同步 `importClip`。

### 4.4 插件链（包装节点模式，推子前/推子后双链）

- 插件**实例**由 Track 持有（控制线程管理，controlLock）。**双链结构**：`plugins`（推子前，图内位于 `TrackProcessor` 之后、发送抽头/推子之前）+ `postFaderPlugins`（推子后，图内位于 `TrackBaseNode` 之后、输出目标之前）。两条链各自独立的 graveyard（`pluginGraveyard`/`postFaderPluginGraveyard` + 旁路标志回收），操作 API 全部成对镜像（`addPlugin`/`addPostFaderPlugin`、`movePlugin`/`movePostFaderPlugin`、…）。
- **延迟实例化（工程打开）**：VST3 创建必须发生在消息线程，重型插件单次实例化可达数秒——工程打开若同步创建全部插件会把整个打开过程卡住（欢迎页冻结）。因此工程/撤销恢复把插件以**骨架 entry** 放置（`loading=true`、`instance==nullptr`、暂存保存时的参数与状态，瞬态不落盘）：打开立即返回，消息线程的 30Hz 扫描每次实例化一个骨架（`ProjectManager::processNextPendingPlugin` → `createPlugin` → `Track::fillPluginSkeleton` 恢复状态/参数 → `Engine::fillPluginSkeletonOnTrack` 触发一次图重建 → `setPluginReady` 清除 loading）。**loading 标志在图重建发布实例之后才清除**——`project.getLoadStatus` 的 `fullyLoaded` 语义 = 插件已实际入图，不存在"报告就绪但听不到"的窗口。**骨架按 pluginId 定位而非链 index**：加载期间链可被 `movePlugin` 重排，按 index 会把实例填进错误的骨架或永久丢失（clip 无此问题——clip 无链内重排 API）。未就绪骨架不出现在图里（`rebuildGraph` 跳过 `instance==nullptr` 条目，信号直通），UI 显示空名插槽、插件就绪后轮询刷新；`plugin.list` 带 `loading` 字段；骨架期调用 `plugin.*` 参数类方法返回 `-32002 PluginNotFound`（插件未就绪 = 不存在）。骨架放置不触发图重建（图不引用它）；每次就绪一次重建（16 轨工程约 36ms，可接受）。撤销快照与保存把骨架连同暂存参数/状态序列化（`buildProjectTree` 对 `loading` 条目写暂存数据），骨架期保存/撤销不丢插件。单个插件实例化期间 UI 仍短暂无响应（消息线程硬约束，见 §6 已知限制）。
- 图内放置 `PluginProcessorNode`（包装实例）：`prepareToPlay`/`processBlock` 委托给实例，`getLatencySamples` 上报实例延迟（图自动补偿），`getTailLengthSeconds` 透传。**延迟补偿机制**：包装节点在构造与 `prepareToPlay` 时读取实例的**有效延迟**——旁路调整后包装节点上报给图的值（无旁路参数插件被旁路时为 0，其余为实例 `getLatencySamples()`，JUCE 9 非虚，为插件经 `setLatencySamples` 自报的成员）——并 `setLatencySamples` 上报；图的渲染序列构建时采样各节点延迟，为**短路径注入延迟线**把各并行路径对齐到最长路径（图输出整体晚最长路径延迟，内部对齐）。图仅在拓扑变化或 `prepareToPlay` 时重建序列并重采样延迟——插件在构建**之后**才上报/改变延迟（VST3 `kLatencyChanged` 通知、状态恢复后切换线性相位/前瞻模式、首次 `processBlock` 后才报延迟的插件、无旁路参数插件被旁路/取消旁路）不会被补偿，该轨会明显早于或晚于其他轨。`Engine::checkPluginLatencyChanges`（消息线程 100ms timer，持 engineLock）把实例当前**有效延迟**（与包装节点同一定义）与上次构建的记录（`pluginLatenciesAtLastBuild`，`rebuildGraph` 末尾全量重记）逐条对比，发现变化即触发一次 `rebuildGraph`——重建在 `prepareToPlay` 重读延迟、新序列补上延迟线，补偿 ≤1 个 timer 周期（100ms）内追平；离线渲染期间跳过（不得在渲染线程下换序列）。**防御性扫描**：实测（真实 VST3 实例 + 脉冲测量）spiff/Uni-L/Pro-L 2 的延迟在创建时或 `prepareToPlay` 后即确定、运行中从不变化（spiff 创建即上报 4480，Uni-L `prepareToPlay` 后 2091，Pro-L 2 后 3115），因此仅延迟变化不会触发该扫描——它们的补偿完全来自建图时采样；旁路翻转（有/无旁路参数两类插件）同样经该扫描追平。
**已知限制**：输出-only 图的总延迟（`Engine::getLatencySamples()` = 图总延迟 + 设备输出延迟）仅经 `system.getInfo` 上报，不用于任何对齐——无输入信号故无需输入补偿；整条混音相对播放头均匀晚最长路径延迟（并行路径已对齐，播放听感一致），自动化参数相对可闻音频有同等微小偏移（<50ms 量级），见 §6。
- **旁路**：JUCE 9 移除了 `AudioProcessor::setBypassed`；包装节点读取 Track 记录的 `std::atomic<bool>` 旁路标志；标志**堆分配**（`unique_ptr<atomic>`），随实例一起延迟回收（包装节点在旧序列中仍引用它）。**host 旁路与插件内部旁路是同一属性**：标志置位时包装节点调插件 `processBlockBypassed()`（JUCE 9 宿主侧旁路入口——VST3 包装对带 `kIsBypass` 参数的插件置该参数为 1 并让插件在内部旁路下处理，无该参数的插件走基类直通），`Engine::setPluginBypass`/`setPostFaderPluginBypass` 置标志的同时同步置该参数（标志与参数同时翻转，无同步竞态窗口）；反向联动由 `checkPluginLatencyChanges` 扫描完成——把插件的旁路参数值镜像回标志，插件编辑器内点旁路后 insert LED 与图节点跟随更新。**延迟上报跟随旁路**：有旁路参数的插件进入自身内部旁路，其上报延迟（多数插件为 0，前瞻/线性相位设计保持）即信号路径的真实延迟，原样上报；无旁路参数的插件被旁路时是真实直通（`processBlockBypassed` 默认不做处理），有效延迟为 0——旁路翻转经有效延迟变化触发图重建追平补偿。
- 参数访问：RPC/UI 直接读写实例参数（`AudioProcessor::getParameters()` 参数树，非废弃的索引 API）；插件参数内部为原子锁存，宿主标准行为。
- 实例**创建必须发生在消息线程**（JUCE VST3 硬性要求：`VST3PluginInstance::initialise` 含 `JUCE_ASSERT_MESSAGE_THREAD`，VST3 规范规定初始化函数仅可在消息线程调用）。`PluginFactory::createPlugin` 内部处理线程跳转：非消息线程（RPC）调用时 `callAsync` 委托消息线程执行并同步等待（堆上等待状态 + 30s 超时防御，超时返回 nullptr 但任务仍会完成——与 `runTopologyUpdate` 同模式）；消息线程（UI）调用直接执行。**禁止**用后台线程创建插件后让消息线程等待其结果（互等会死锁卡死程序）。
- 实例销毁在控制线程；add/remove 后必须 `runTopologyUpdate` 重建图。

### 4.5 自动化系统

- 每条曲线 `(trackId, paramId) → AutomationCurve`（有序点列，插值：**音量类曲线**（`"volume"`、`"send:<i>:volume"`）在 dB 位置空间插值 `AutomationCurve::interpolateGain`——与编排视图包络线的 dB Y 轴一致，屏幕上的一条直线段即 dB 位置空间线性，播放增益精确落在所画折线上；**其余参数**（pan/mute/插件参数/发送静音/发送声像）线性插值 `AutomationCurve::interpolate`）。paramId 取值：`"volume"`/`"pan"`/`"mute"`（轨道基础参数）、`"plugin:<i>:<p>"`（推子前链第 i 个插件的第 p 个参数）、`"postfader:<i>:<p>"`（推子后链第 i 个插件的第 p 个参数）、`"send:<i>:volume"`/`"send:<i>:pan"`/`"send:<i>:mute"`（第 i 个发送的音量/声像/静音）。
- **写路径**：RPC/UI 的 `automation.setPoint/removePoint/clear` → 入 `AudioCommandQueue` → 音频线程 block 起始 drain → `AutomationSystem::applyCommand`（SpinLock try-lock）修改 map。**音频线程是 map 唯一写者** → 控制线程读（`getCurvePoints` 持 SpinLock 拷贝）与音频线程读（免锁，因写者唯一）均安全。
- **drain 在所有 block 执行（含传输停止时）**：UI 在停止状态下编辑曲线（双击加点/拖点/删点）必须立即可见，若只在播放分支 drain，点不会写入 map（`getCurvePoints` 读不到）。播放分支额外执行 `updateAutomation` 应用曲线。
- **传输停止时图仍处理**（用户需求：暂停后电平表继续实时反映轨道电平——含持续发声效果器的自生噪声）：`audioDeviceIOCallbackWithContext` 在非渲染状态下每 block 都执行 `graph.processBlock`；**片段渲染**（`Track::renderClips`）经 `TrackProcessor` 的 `(playing || rendering)` 门控在暂停时静音（冻结播放头不得原地重复渲染同一帧产生恒定音）、**设备输出与 AudioMonitor 写入**仅在播放分支（暂停时扬声器静音）、`updateAutomation`/播放头推进仅在播放分支。离线渲染（`rendering=true`，传输停止）自驱图处理，片段照常渲染。
- try-lock 竞争失败 → 命令保留在 `Engine::pendingCommand` 单槽，下个 block 重试。
- **应用**：`Engine::updateAutomation` 在每 block 渲染前把当前播放位置插值到目标参数——轨道原子（volume/pan/mute，`findCurve` 免锁；pan 曲线值 0..1 重映射为 -1..1，0.5=居中，与 ControlAPI 契约一致；**volume 曲线经 `getGainValueAtTime` 在 dB 位置空间插值后直接得到 `setVolume` 的线性 0..2 增益**——曲线值 0.5=0 dB 单位增益、1.0=+6 dB，播放与编辑器所画折线逐点一致，见 `Utils/GainConversions.h`）、插件参数（`AudioProcessorParameter::setValue`，JUCE 保证线程安全）、发送音量/声像/静音原子（**发送音量与轨道音量同语义**：同样 dB 位置空间插值、曲线值 0.5=0 dB → 增益 1.0，写入 0..2 发送增益原子；**发送声像与轨道声像同语义**：曲线值 0..1 重映射为 -1..1、0.5=居中，写入发送声像原子）。插件与发送目标不直接读 Track 的插件/发送向量（控制线程锁保护），而是经**图构建时发布的自动化目标快照**（`TrackArray::automationSnapshots`，见 §4.1/§4.2）：快照预先构建 paramId 字符串并持有参数/原子裸指针，音频线程零分配；快照随 `rebuildGraph` 与轨道数组一起原子发布，其指针生命周期由延迟回收保证。
- **发送音量/声像/静音**：`Track::SendEntry`（targetId + 堆分配 volume/pan/muted 原子，graveyard 延迟销毁），图中 `SendBaseNode` 每 block 读原子经 dsp::Gain + dsp::Panner 应用（音量增益无平滑、声像平滑，与轨道推子同手法，见 §4.1）。
- **推子后插件参数**：与推子前插件同构，paramId 前缀 `"postfader:<i>:<p>"`；快照、曲线清理（`automationRemovePostFaderPluginCurves`/`automationSwapPostFaderPluginCurves` 命令）、`automationParamDisplayName` 均已覆盖。
- **删除闭环（曲线清理）**：删除轨道/插件/发送、移动插件时，相关曲线的数据与启用状态必须跟随链结构变化，否则 map 里残留孤儿曲线（`plugin:<i>:`/`send:<i>:`/`postfader:<i>:` 的索引还会错位）。清理走两条路径，均为**控制线程发起**：
  - 删除编组轨道时，指向它的发送被批量移除（`Track::removeSendsTo`）——每条被删发送同样走下方闭包（`pruneAutomationParams("send", i)` + `automationRemoveSendCurves` 命令，索引从大到小逐个清理，重编号保持有效）；`clearAllTracks`（工程加载）直接调 `AutomationSystem::clearAll()`（持 SpinLock、传输停止，文档化的安全条件）。
  - **曲线数据**（`AutomationSystem` map）：经命令队列派发新命令类型（`automationClearTrack`/`automationRemovePluginCurves`/`automationRemoveSendCurves`/`automationSwapPluginCurves`）由音频线程在 block 起始执行——与常规写入同构，播放中删除也安全；`pruneIndexedCurves` 重建 map（整条曲线 `std::move`，无逐点拷贝）。
  - **启用/选中状态**（`Track::enabledAutomationParams`）：控制线程直接改（`pruneAutomationParams`/`swapAutomationParamIndexes`，controlLock 下）。
  - UI 层"删除曲线"（编排视图右键空白 / 轨道列表下拉框右键 / **自动化参数选择器点灭已启用项**）清除曲线数据（`automationClear` 命令）并 `removeEnabledAutomationParam`（选择器点灭的确认对话框行为见 UiDesign.md §8.5）。**删除时参数落位曲线首点**：`automationClear` 在音频线程 erase 前先把曲线第一个点（时间最小编号 0）的值写入参数目标（轨道原子 / 快照插件参数 / 发送原子，`Engine::settleAutomationParam`，与 `updateAutomation` 同一映射）——落位与 erase 在同一 drain pass，本 block 的 `updateAutomation` 已看不到曲线、不会覆盖落位值；空曲线（无点）不落位。RPC `automation.clear` 走同一命令，同样落位。
- **新曲线初始值**：编排视图为空曲线绘制的虚线基线位于参数**当前值**处——`automationParamCurrentValue`（Engine.cpp，与 `automationParamDisplayName` 同层）实时读推子原子/插件参数/发送原子并换算到曲线空间（volume 增益 0..2 → /2、pan -1..1 → (v+1)/2、插件参数直接取归一化值，与 `updateAutomation` 的映射一致）；双击基线上的**首个控制点值即当前值**（曲线初始值取推子/pan/效果器已设值，而非默认 0.5），时间取鼠标位置。基线跟随当前值，推子/旋钮变化后基线随之移动。
- 注意：drain 时 map 插入是**音频线程上稀有的小分配**——这是对"音频线程零分配"规则的一个有界例外（仅当有命令到达时，每命令一次，µs 级），已文档化接受；链结构清理命令同理（每次链编辑一条命令，重建 map 一次）。

### 4.6 lock-free 命令队列（规格 S6）

`Utils/AudioCommandQueue.h`：

- **MPSC**：多个生产者（RPC/UI 线程）用一把小互斥锁串行 append（消费者永不等锁）；单个消费者（音频线程）免锁，用 SPSC 原子握手（writePos/readPos，release/acquire 序）。
- 槽位 `AudioCommand` 含 `juce::String`：消费者**move** 出 String（指针窃取，零分配）；槽的旧 String 由下一个生产者覆盖时析构（生产者侧）。
- 满则丢弃并记日志（容量 256，自动化命令频率极低）。
- `Engine::drainCommandQueue` 在每个 block 起始调用（传输停止时也排空，保证停止状态下的曲线编辑立即生效，见 §4.5）。

### 4.7 插件扫描（子进程 + SEH + 黑名单）

- **为什么子进程**：本机 39 个 VST3 包中部分插件（如 Overloud Gem Comp670）扫描时会崩溃**甚至损坏宿主堆**（SEH 只能捕获异常本身，无法挽回堆损坏）。进程内扫描会反复崩溃宿主。
- 主进程启动：先加载 `plugin-list.xml` 缓存；无缓存则 `PluginScanner::startBackgroundScan()` 派生 `Mixotype.exe --scan-plugins` 子进程，完成后消息线程回读缓存（`loadCachedList` + `onScanFinished` 回调）。
- **启动等待**：开屏页（`StartupSequence`）在无缓存时等待扫描完成才进入主界面（`onScanFinished` 回调驱动，5 分钟超时防御——超时先进主界面，扫描完成后缓存仍会被回读）；有缓存时立即进入。
- 子进程：`MixotypeApplication::initialise` 检测命令行 → 纯扫描 + 写缓存 + `quit()`。
- **SEH 保护**（`ScanProtector.cpp`）：`__try/__except` 包住扫描循环（独立函数避免 C++ 对象展开限制），插件崩溃时跳过剩余扫描但仍写已得结果。
- **dead man's pedal**：`plugin-scan-deadman.txt` 记录崩溃插件，下次扫描将其排到最后重试。
- **单实例检测**：`moreThanOneInstanceAllowed()` 对 `--scan-plugins` 返回 true（否则子进程会被 JUCE 单实例机制拦截，initialise 不执行——缓存永远不生成）。

### 4.8 JSON-RPC 控制层

- 协议：换行分隔的 JSON-RPC 2.0；`StreamingSocket` 非阻塞读。客户端读循环：`waitUntilReady(true, 100)` 等待**可读**（socket 几乎总是可写，等可写会让循环在无数据时满转烧 CPU）+ `read(false)` 非阻塞读；**`read` 返回 0（对端关闭）或 <0（读错误）一律 break 断开**（JUCE 对 EAGAIN 返回 -1、仅 EOF 返回 0）——否则关闭的连接保持"可读"状态，循环以 100% CPU 空转（Linux 实测触发：冒烟测试的 nc 连接退出后两个客户端线程各烧满一核）。监听 socket 是服务器成员：`waitForNextConnection` 的 `accept` 为阻塞模式，`stop()` 关闭监听 socket 唤醒它（否则线程与 `join` 永久挂起、退出卡死）。
- **客户端线程全量 join**：`stop()` 先 join 服务线程，再关闭全部存活客户端 socket（唤醒阻塞读）并 join 每个客户端线程，随后才销毁 dispatcher——detached 客户端线程会在 shutdown 后引用已析构的 dispatcher（use-after-free）。客户端不发 `\n` 时缓冲上限 1 MiB，超限断开。
- `CommandDispatcher::dispatch` 全程持 `commandLock` 串行化所有命令（多客户端不并发改引擎）；再叠加 engineLock/controlLock 与 UI 线程协调。
- **方法注册表分发**：每个方法是一个 `RpcMethod` 子类（`methods/` 按域分组），在 `MethodRegistry` 按完整方法名注册（`registry.add<XxxMethod>("track.create")`，重复注册断言）。`dispatch` 流程固定：解析请求 → 注册表查找（未命中 `-32601`）→ `validateParams` 按方法的 `ParamSchema` 契约校验（缺必填/类型不符 → `-32602`）→ `execute(ctx, params)` → 捕获 `RpcError` 统一转错误信封。`params` 缺省等价于 `{}`（JSON-RPC 2.0 规范）。资源不存在等领域错误经 `ExecutionContext::requireTrack` 等助手抛出 `-32000` 系领域码（TrackNotFound/PluginNotFound/...，见 [ControlApi.md](ControlApi.md) §5）。新增方法 = 一个 `RpcMethod` 子类 + 一行注册，不触碰分发主逻辑。
- 方法分组：`project.*` `history.*` `transport.*` `track.*` `clip.*` `plugin.*` `automation.*` `audio.*` `system.*`（完整清单见 [ControlApi.md](ControlApi.md)）。
- 语义：读操作同步返回；变更操作（自动化）入队后立即确认（fire-and-confirm）；`project.load` 等重操作要求传输停止。
- 无效 JSON 返回 `-32700`（id null）。

### 4.9 音频监听

- `RingBuffer<float>`：SPSC，留一格区分满/空；生产者=音频线程，消费者=AI 进程线程。
- `AudioMonitor`：交错缓冲在 `startMonitoring` 时**预分配**（音频线程零分配）；`Engine` 播放分支每 block 写入主输出；`audio.startMonitor/stopMonitor/getBufferStats` 由 RPC 控制。
- 跨进程共享内存（完整形态）**未实现**——当前为进程内环形缓冲，见 §6。

### 4.10 导出（离线渲染 / 实时导出）

- `Engine::renderToFile(file, numSamples, progress)`：要求传输停止；置 `rendering` 原子标志（`play()` 拒绝、音频回调跳过处理；**回调同时跳过命令 drain**——渲染线程自己驱动 updateAutomation，并发 drain 会竞争曲线 map）；循环 `updateAutomation + graph.processBlock` 并推进 position（自动化生效）；WAV float32 写出（播放采样率）。`progress` 为可选回调，每 block 从渲染线程调用（0..1，必须廉价——UI 侧经 callAsync 转发），**返回 false 中断渲染**并返回失败结果（部分文件由调用方清理）。
- 时长由 `ProjectManager::calculateProjectLength()` 计算（最后片段结束 + 2s 尾音）。
- `ProjectManager::exportAudio`（导出选项：范围 = 全工程/循环区、位深 = 16/24/32、采样率 = 工程/自定义）：先渲染到同目录临时 WAV（播放采样率 float32），目标率/位深不同时读回经 SRC（与导入同一 Lagrange 插值路径）按目标位深重写（JUCE 16/24-bit 写出自带 dither），成功即替换目标文件。**全工程导出从位置 0 开始渲染；循环区导出从 loopStart 开始**。目标目录自动创建。`progress` 可选回调报告 0..1（渲染段 0..95%、重编码 95..100%），**返回 false 即取消**：中断渲染/重编码，删除临时渲染文件与未完成的目标文件后返回失败。
- **UI 导出在工作线程执行**（`MainContent::ExportThread`，消息线程保持响应、模态进度窗口得以动画）：渲染进度经 callAsync 节流（~12 次/秒）更新 `ProgressDialog`，完成/失败回调同样经 callAsync（SafePointer 守卫退出竞态）；`MainContent` 析构 join 导出线程（退出等待导出完成）。**导出进度窗口带取消按钮**（UiDesign.md §5.13d）：点击置起 `ProgressDialog::isCancelRequested` 原子标志，导出线程每 block 轮询（经 progress 回调返回 false）中断并清理临时文件；完成回调识别为用户取消则不弹错误框。RPC 的 `project.export` 仍同步执行（无进度窗口、不可取消）。
- **实时导出**（`Engine::renderToFileRealTime(file, numSamples, muteOutput, progress)`，主流 DAW "real-time export" 语义）：工程**正常播放**——插件、自动化、计量与现场一致——同时把 master 输出录制成 WAV float32（播放采样率），导出时长 = 实际播放时长。数据路径：音频回调把每 block 的 master 输出交错写入**预分配 SPSC 环形缓冲**（`RealTimeExportCapture`，2s 容量，音频线程零 I/O、零分配；写不下置 overflow 标志），导出线程排空环形缓冲写盘并实时跟上。传输控制：`exportAudio` 预置 position = 渲染起点后 `play()`（可监听，`muteOutput` 时设备输出静音但录音/监听/电平表照常）；**导出期间循环区不 wrap**（导出范围必须线性）；回调在 position 到达导出终点时**裁剪末块**（超出的部分不进文件）并冻结播放头、停止走带。终止路径：`progress` 返回 false 置 `realTimeExportCancel` 原子标志（回调停止走带）→ 排空余量 → 失败返回（部分文件由调用方清理）；环形缓冲 overflow（磁盘跟不上）或 3s 无新数据（走带/设备被停止）同样失败返回，不挂起。capture 对象在结束时经 **blockCount +2 延迟回收**（`retiredRealTimeCapture`，与轨道/插件同一模式）。`renderToFile`/`renderToFileRealTime` 互斥（并发导出返回失败）；实时导出要求设备在运行。RPC `project.export` 的 `realTime`/`mute` 参数走同一路径（同步阻塞调用方线程）。

### 4.11 工程文件

格式规范见 [ProjectFileFormat.md](ProjectFileFormat.md)。要点：ValueTree→XML；轨道按原 id 重建；插件按扫描 ID 以**骨架恢复、消息线程逐个实例化**（见 §4.4，避免重型插件把打开卡在消息线程）并恢复参数/状态（Base64）/旁路；加载要求传输停止（自动化直接写 map 的前提）；**片段以骨架 clip 放置、音频与波形峰值由后台导入 worker 并行加载**（与拖放导入同一机制，消息线程不被音频 I/O 阻塞）。**撤销/重做恢复（`restoreStateXml`）不走骨架路径**：恢复前把内存中仍存活的片段音频与插件实例收集为池（`RestorePool`，片段按解析后路径、插件按轨道/链/id 匹配），恢复时直接复用，未命中项（快照新增）才退回骨架/延迟实例化；未匹配的插件实例经引擎 graveyard 延迟回收。

`load()` 可运行在 UI 消息线程（菜单打开）或 **RPC 线程**（`project.load`）。RPC 路径下消息线程未被占用，30Hz 片段扫描会在 `applyProjectTree` 执行期间并发启动（入队骨架、实例化插件），因此 `currentFile` 在 `applyProjectTree` **之前**发布并经 `currentFileLock` 保护、`pendingPlugins` 队列与 `importQueue` 同用锁——扫描早启动反而让加载与工程恢复并行（打开总耗时不变）。

**视图状态（随 .mxp 持久化，格式见 ProjectFileFormat.md §2/§4）**：播放位置在加载路径恢复（引擎原子写，任意线程安全；撤销/重做不移动播放头）；时间轴缩放与轨道高度经 `ProjectManager::viewStateBuilder/viewStateApplier` 回调与 UI 交换——保存时 `viewStateBuilder` 可能运行在 RPC 线程，编排视图用 30Hz 定时器镜像到**加锁快照**供其读取；加载时 `viewStateApplier` 经 `callAsync` 延迟到消息线程应用（并校验加载的文件仍是当前工程，防过期应用）。视图状态**不在撤销快照内**（`buildProjectTree` 只含引擎状态）。

**工程目录模式**：目录布局（`Audio/` 原始素材副本、`Cache/` SRC 缓存、`Peak/` 波形峰值缓存）与文件命名见 [ProjectFileFormat.md](ProjectFileFormat.md) §1/§6。实现细节：`Cache/` 文件名 = 源路径+大小+mtime 的 FNV-1a 哈希 + `@目标采样率.wav`（哈希含 mtime，源文件变更即失效）；`Peak/` 为 `ClipPeaks` 三级**逐声道** min/max 金字塔（块 256/4096/65536 采样、声道主序交错，键与 SRC 缓存相同）——编排视图按当前缩放选最粗且块 ≤ 1 像素的层级、每像素列读 1–16 块（立体声拆分视图取指定声道偏移，单声道视图跨声道聚合）；加载/导入时读缓存或从已载缓冲计算并写盘；撤销/重做恢复复用内存中 peaks，仅未命中片段读盘。格式版本 2：旧 v1（跨声道聚合）缓存版本不符即重新计算。

**清理缓存（Project 菜单）**：`ProjectManager::previewUnusedFiles`/`cleanUnusedFiles` 收集**当前工程状态 + 全部 undo/redo 快照**（`captureStateXml` + 各快照 XML 解析）中的 clip 存储路径为"被引用"集合：`Audio/` 文件按解析后的绝对路径匹配，`Cache/`/`Peak/` 条目按文件名 `<hash>@<rate>` 的哈希前缀匹配（对被引用源文件计算 `AudioFileUtils::cacheKeyFor`，命中即保留、与 rate 后缀无关）。未被引用的文件被删除；UI 先预览（文件数 + 释放字节）经确认后执行，删除时**重扫**——弹窗期间新产生的快照同样受保护。要求已保存工程（无工程目录报错）；仅动磁盘，不进撤销栈、不标脏。

**采样率模型**：clip 播放以**设备（播放）采样率为准**（引擎对样本 buffer 1:1 索引），因此导入/加载的音频一律 SRC 到**当前设备采样率**（4 点 Lagrange 插值，控制线程一次性离线转换；JUCE 9 的 `GenericInterpolator::process` 第 4 参数是输出样本数、返回消耗的输入数，`speedRatio = 源采样率/目标采样率`）。工程采样率是**元数据**：新建时设置、加载时自动尝试 `AudioDeviceManager::setAudioDeviceSetup` 切换设备到工程采样率（失败仅记日志，clip 仍按实际设备率 SRC，播放速度正确）。无 `sampleRate` 属性的工程文件以当前设备采样率为准。

**无工程状态**：应用启动与 `ProjectManager::closeProject()` 后处于无工程状态（`isProjectOpen() == false`，引擎保持最小态——master 总线存活、无用户轨道）。`closeProject()` 清理引擎（clearAllTracks + 自动化 + 传输复位）与全部工程元数据（currentFile/名称/采样率/位深/撤销栈/dirty），**不建新工程、不切换音频设备**（与 `newProject` 的关键区别）。UI 侧由 `MainContent::updateLayoutForProjectState` 依此切换欢迎页/DAW 面板（UiDesign.md §8.7）；RPC 的同步修改方法经 `beginUndoAction` 的无工程守卫自动失效（`isDirty()` 亦恒 false）。

### 4.12 日志与崩溃捕获

- **AppLogger**（`MIXO_LOG` 宏）：带时间戳写 `<exe>/logs/mixotype-<时间戳>.log`，保留 5 个。仅消息/控制线程调用（音频线程禁止 I/O）。
- **CrashHandler**：`main` 前静态安装（纯 Win32，不依赖 JUCE，静态初始化期崩溃也能捕获）。未处理异常时写：
  - `<exe>/crashes/mixotype-<时间戳>.txt` — 异常码/地址/模块偏移/**StackWalk64+SymFromAddr 符号化调用栈**/线程 ID
  - `.dmp` — MiniDumpWriteDump 迷你转储
  - 处理器自身防重入（`TerminateProcess` 兜底）。
- 崩溃调试流程：读 .txt 的符号栈定位 → 必要时用 .dmp 深挖。

---

## 5. 修改代码必须遵守的红线

1. **音频线程**：不锁、不分配、不 I/O（唯一例外：命令 drain 中自动化 map 的稀有插入，§4.5）。
2. **graph 拓扑变更**一律经 `Engine::runTopologyUpdate`，且不得持有 engineLock 等待。
3. **延迟回收**：控制线程移除被音频线程引用的对象时，走 graveyard + blockCount 阈值；交换出的旧指针若等于控制侧副本，只 delete 一次。
4. **UI 组件**通过 `trackId` + `engine.getTrack()` 访问轨道（禁止持有跨生命周期的 `Track&`）。
5. **插件实例**生命周期由 Track（控制线程）管理；包装节点引用实例/旁路标志时，二者必须同步延迟回收。
6. 新共享数据：要么原子交换+延迟回收（不可变快照），要么文档化的锁；音频线程侧必须免锁。
7. 新增 `.cpp` 必须加入 `CMakeLists.txt` 的 `target_sources`；头文件 `#pragma once`；类加 `JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR`。
8. JUCE 9 API 差异：无 `GainProcessor`/`setBypassed`/`prepare()`/`deleteThisWindow`/`Component::onMouseDown`；`addDefaultFormats()` 已删除（用 `addDefaultFormatsToManager`）；`getMenuForIndex` 带菜单名参数；`AudioFormatWriter::write` 是 int 版（float 用 `writeFromFloatArrays`）；`Array::sort` 不收 lambda；**`File::createOutputStream()` 打开即追加（OPEN_ALWAYS + 指针移到文件尾），覆盖写前必须先 `deleteFile()`**（缓存重写/离线渲染/导出目标；原子覆盖用 `replaceWithText`/`replaceWithData`）。写码前先 grep 本地 JUCE 头确认签名。
9. 日志用 `MIXO_LOG`；崩溃机制勿动（`Main.cpp` 的静态安装顺序）。
10. 扫描缓存/黑名单/日志/崩溃目录固定在程序目录（`getAppDirectory` 模式），勿改回用户目录。

---

## 6. 已知限制与后续工作建议

| 限制 | 说明 | 建议方向 |
|------|------|---------|
| 共享内存跨进程监听 | 完整形态未实现，当前为进程内环形缓冲 | 按规格实现 `Utils/SharedMemory`（Windows 命名共享内存 + 双缓冲头） |
| 自动化曲线形状 | 无贝塞尔/平直段（现仅直折线；音量曲线已为 dB 感知插值，其余参数线性插值，见 §4.5） | 曲线点增加插值模式字段 |
| 录音 | 无输入录制 | Transport 增加 record 状态 + 录制 Clip |
| 撤销粒度 | 整工程快照（撤销/重做复用内存中片段音频与插件实例，仅快照新增项重新加载/实例化） | 命令式增量撤销 |
| 命令 drain 稀有分配 | 自动化 map 插入在音频线程 | 预分配曲线槽位或控制线程预构建节点 |
| 工程全量音频就绪耗时 | 打开即响应（骨架 clip），但全部 clip 音频在后台 4 worker 并行加载，多轨大工程全就绪需数秒至数十秒（Debug 构建更慢）；未就绪片段播放为静音 | AI 工作流经 `project.getLoadStatus` 轮询等待 `fullyLoaded` 后再开始；如需内存有界可演进为淘汰策略 |
| 插件实例化阻塞消息线程 | VST3 创建必须在消息线程（JUCE 硬性约束），工程打开采用延迟实例化（§4.4）后单个重型插件创建期间（数秒级）UI 仍短暂无响应 | 进程外插件托管（子进程隔离 + 加载不卡主进程）为远期方向 |
| 扫描子进程耗时 | 实测约 220s（~470 插件，含 WaveShell 等大包）；开屏页等待期间有超时防御（5 分钟） | 进度回调到 UI；跳过可忽略插件 |
| SRC 质量 | 导入/导出用 4 点 Lagrange（速度快、控制线程不卡 UI） | 可升级 WindowedSinc（慢 20-50 倍，需后台线程转换）或引入 libsamplerate |
| 输出端无峰值保护 | 无 true-peak 检测与输出限制器：float32 渲染/监听可超 0dBFS（float 不截断，超载不预警）；导出转 16/24-bit 时 JUCE 抖动只处理量化、不做限幅，超 0dBFS 被截断产生破音 | 输出链加 true-peak 仪表与/或限制器；导出前限幅 |
| MIDI 轨道 | 类型存在但无 MIDI 录制/合成 | 接入 Synthesiser + MIDI 文件 |
| 图总延迟不用于对齐 | 输出-only 图：并行路径在内部已对齐（§4.4），但整条混音相对播放头均匀晚最长路径延迟（含插件延迟），自动化相对可闻音频有同等偏移（<50ms 量级）——无输入信号故无需输入延迟补偿 | 如需消除可闻偏移，可在输出缓冲后做总延迟补偿（在设备回调末尾延迟 totalLatency 后再写输出，配合播放头补偿） |

---

## 7. 验证清单

改动后验证流程：

```bash
# 1. 构建
& $cmake --build build --config Debug

# 2. 冒烟：窗口出现、端口 9832 监听、日志写入 <exe>/logs/
./build/Mixotype_artefacts/Debug/Mixotype.exe

# 3. JSON-RPC 冒烟（逐行发送 JSON，大响应按括号平衡读取，见 ControlApi.md §2）
# 4. 崩溃回归：检查 <exe>/crashes/ 无新增
```

已有自动化验证覆盖：轨道/片段/自动化/传输/保存/加载/导出 WAV 往返、真实 VST3 加载与参数读写、4 轮压力测试稳定性。改动涉及音频引擎/图/线程模型时，建议重复 §4.2–4.6 涉及路径的压力测试。

---

## 8. 附录：开发环境配置

### 8.1 工具链

| 工具 | 版本 | 路径 |
|------|------|------|
| Visual Studio | 2026 (18.x) Community | `D:\Program Files\Microsoft Visual Studio\18\Community` |
| MSVC 编译器 | 19.51.36252.0 | `D:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\cl.exe` |
| CMake | 4.3.1-msvc1 | `D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe` |
| Windows SDK | 10.0.26100.0 | 系统默认 |
| Git | 2.33.0 | 系统 PATH |
| JUCE | 9（仓库 main 分支） | `src/ThirdParty/JUCE` |

### 8.2 CMake 使用方式

配置命令见 §1.2。参数说明：

- `-B build` — 构建目录为 `build/`
- `-G "Visual Studio 18 2026"` — 使用 VS 2026 生成器
- `-A x64` — 目标架构 x64

输出目录：`build/Mixotype_artefacts/Debug|Release/Mixotype.exe`

### 8.3 VS 2026 工作负载

已安装组件：

- **使用 C++ 的桌面开发**（Desktop development with C++）
  - MSVC v143 - VS 2026 C++ x64/x86 生成工具
  - Windows 11 SDK (10.0.26100.0)
  - C++ CMake tools for Windows
  - C++ 核心功能

### 8.4 JUCE 模块

JUCE 作为源码**vendor 进主仓库 git 跟踪**（`src/ThirdParty/JUCE/`，固定于某 master 提交，含四处修补——CMake 兼容、`StoredMemoryFonts` 退出崩溃、SIMD int64 特化与 Win32 非客户区点击键盘焦点，见 §8.6；非 git submodule），通过 `add_subdirectory(src/ThirdParty/JUCE)` 集成。使用的模块：

| 模块 | 用途 |
|------|------|
| `juce_audio_basics` | 音频基础类型（AudioBuffer, MidiMessage 等） |
| `juce_audio_devices` | 音频设备管理（ASIO, WASAPI, CoreAudio） |
| `juce_audio_formats` | 音频文件格式读写（WAV, FLAC, MP3） |
| `juce_audio_processors` | 插件宿主框架（VST3, AU） |
| `juce_audio_utils` | 音频 UI 组件（AudioThumbnail, 等） |
| `juce_core` | 核心工具（String, File, Thread, 等） |
| `juce_data_structures` | 数据结构（ValueTree, UndoManager） |
| `juce_dsp` | DSP 工具（滤波器, 延迟线, FFT） |
| `juce_events` | 事件系统（MessageManager, Timer） |
| `juce_graphics` | 2D 图形渲染 |
| `juce_gui_basics` | UI 基础组件（Component, Button, 等） |
| `juce_gui_extra` | 额外 UI 组件（WebBrowser, 等） |

### 8.5 编译定义

| 宏 | 值 | 说明 |
|----|-----|------|
| `JUCE_WEB_BROWSER` | 0 | 禁用内嵌浏览器 |
| `JUCE_USE_CURL` | 0 | 禁用 CURL |
| `JUCE_VST3_HOST` | 1 | 启用 VST3 宿主 |
| `JUCE_PLUGINHOST_VST3` | 1 | 启用 VST3 插件加载 |
| `JUCE_PLUGINHOST_AU` | 0 | 禁用 AU（仅 macOS） |
| `JUCE_PLUGINHOST_VST2` | 0 | 禁用 VST2（需额外授权） |

### 8.6 已知环境问题

**C 语言支持**：JUCE 要求项目声明 C 语言支持，否则配置阶段报错 `A C compiler is required to build targets that depend on JUCE`。修复：`project(Mixotype VERSION 0.1.0 LANGUAGES C CXX)`。

**JuceHeader.h 未生成**：如果编译报错 `无法打开包括文件: "JuceHeader.h"`，检查 CMakeLists.txt 是否调用了 `juce_generate_juce_header()`。

**C4819 编码警告**：JUCE 源码中的 harfbuzz 库包含非 ASCII 字符，编译时产生 C4819 警告。此警告可忽略，不影响构建结果。

**源码编码（/utf-8）**：Mixotype 目标已启用 MSVC `/utf-8`。原因：MSVC 默认按系统代码页（中文系统为 GBK）解读无 BOM 的 UTF-8 源文件，中文注释的字节序列可能被误配成 DBCS 双字节而吞掉换行，导致注释"吃掉"下一条语句，报 C2447"缺少函数标题"。`/utf-8` 同时设定源/执行字符集，中文注释与中文 `juce::String` 字面量（JUCE 按 UTF-8 解读 `const char*`）均正确。**勿移除该选项**；若新建 CMake 目标，同样需要它。

**CMake 4.x 与 JUCE 版本文件不兼容**：CMake 4.3 移除了 `write_basic_package_version_file` 的 `COMPATIBILITY ExactVersion` 值，而 vendored JUCE 的 `CMakeLists.txt`（`src/ThirdParty/JUCE/CMakeLists.txt:143`）原样使用会在首次配置或 CMakeLists 变更后重新配置时报错 `Bad COMPATIBILITY value`。**修补方式：该文件改用 `SameMajorVersion`**（版本门控语义不变）。升级 JUCE 后需重新应用此修补。

**JUCE 内存字体注册表单例退出时崩溃（`StoredMemoryFonts`）**：`src/ThirdParty/JUCE/modules/juce_graphics/fonts/juce_Typeface.cpp` 的 `StoredMemoryFonts::get()` 采用**有意泄漏**（`new StoredMemoryFonts()` 堆分配、不销毁），保证单例存活期覆盖所有 token 擦除；运行时行为不变（进程级单例，泄漏一个空 list 无影响）。原因：函数内静态对象（内部 `std::list` 保存内存字体的注册 token）与应用侧命名空间级静态缓存（`UI/MixotypeLookAndFeel.cpp` 的 `misansRegular`/`misansBold`，静态初始化期构造，退出时晚于运行期构造的单例析构）存在析构顺序冲突——静态析构阶段释放最后一引用 → `CachedTypefaces::~CachedTypefaces` → 对已销毁的 list 执行 `erase` → MSVC Debug 断言 **"list erase iterator outside range"**（实测崩溃栈：`initterm_e` → `misansBold` 析构 → `StoredMemoryFonts::remove`）。**升级 JUCE 后需重新应用此修补**；同模式隐患（函数内静态 `std::list` + 析构期 erase）在 `juce_GraphicsContext.cpp` 的 `GlyphCacheRegistry` 同样存在，若升级后出现同类退出断言，按同一方式修补。

**Win32 非客户区点击后键盘焦点丢失**：`src/ThirdParty/JUCE/modules/juce_gui_basics/native/juce_Windowing_windows.cpp` 的 `Win32ComponentPeerImpl::onNcLButtonDown` 新增焦点恢复。原因：点击自定义标题栏/窗体按钮/缩放边缘（非客户区）激活窗体时，`WM_MOUSEACTIVATE`+`WM_SETFOCUS` 会把焦点更新**推迟到下一个客户区鼠标事件**（`handleSetFocus`，见 `WM_SETFOCUS` 分支的 `gotMouseActivate` 判定），而非客户区点击永远不会产生客户区事件——于是焦点恢复永不执行，窗体无任何组件持有键盘焦点，JUCE 的按键路由（经 `Component::currentlyFocusedComponent`）全部失效，快捷键需再点击任意控件才恢复。**修补方式**：`onNcLButtonDown` 开头在 `mouseActivateFlags == (gotMouseActivate | gotSetFocus)`（本次点击确实激活了窗体）时立即 `handleSetFocus()` 并清零标志——与客户区点击路径行为一致（恢复失焦前最后聚焦的组件）。仅 Windows 平台受影响（Linux/macOS 无此推迟机制）。**升级 JUCE 后需重新应用此修补**。

**JUCE SIMD int64 特化缺失（Linux LP64 编译失败）**：`src/ThirdParty/JUCE/modules/juce_dsp/native/juce_SIMDNativeOps_sse.h` 与 `juce_SIMDNativeOps_avx.h` 的 `SIMDNativeOps<int64_t>`/`SIMDNativeOps<uint64_t>` 特化以 C `int64_t` 为键，而 JUCE 的 `juce::int64` 在非 MSVC 平台定义为 `long long`（`juce_core/maths/juce_MathsFunctions.h`）。MSVC（LLP64）下 `int64_t == long long` 恰好匹配；Linux LP64 下 `int64_t == long` ≠ `long long`，任何 `SIMDRegister<juce::int64>` 实例化（`Track`/`Engine`/`ProjectManager` 的 `juce::int64` 用法）报 `invalid use of incomplete type 'SIMDNativeOps<long long>'`。**修补方式**：两文件 `namespace juce::dsp` 结束前新增 `SIMDNativeOps<long long>`/`<unsigned long long>` 继承别名特化（`#if ! defined (_MSC_VER)` 守卫，LLP64 无需）。**升级 JUCE 后需重新应用此修补**。

**`ProjectManager::exportAudio` 不提供默认实参（GCC 编译要求）**：`ExportOptions` 是含默认成员初始化器的嵌套聚合，GCC（区别于 MSVC）拒绝在包含类内值初始化它（"default member initializer required before the end of its enclosing class"）。全部调用点显式传参（见 §4.10）；如需省略 `options` 的调用形式，改用重载而非默认实参。

**Linux 平台构建**：实测验证于 WSL2 Ubuntu 22.04（GCC 11.4 + CMake 3.22 + Ninja）；构建命令与依赖见 [Agents.md](Agents.md) §5。项目源码侧的平台守卫：`CrashHandler`（`#ifdef _WIN32`，POSIX 空实现）、`ScanProtector`（`#if defined(_WIN32)` SEH 路径 + POSIX 无保护路径——扫描始终在子进程，插件崩溃只影响子进程，两种平台宿主行为一致）。Linux 下无崩溃报告（POSIX 分支为空实现）与扫描崩溃跳过（子进程死亡，下次扫描重试）。

### 8.7 跨平台构建参考

| 平台 | 命令 |
|------|------|
| macOS | `xcode-select --install`; `cmake -B build -G "Xcode"`; `cmake --build build --config Debug` |
| Linux (Ubuntu/Debian) | 见 [Agents.md](Agents.md) §5（Windows 命令同节） |
