# App 模块指南（应用入口与工程管理）

> 本文件是 `src/App/` 模块的工作手册：模块职责、文件结构、关键机制与开发状态，是**本模块代码的权威说明**。改动本模块前必读。
> 全局约定（三类线程总表、全部红线、构建、已知限制）见 [../../docs/Agents.md](../../docs/Agents.md)；`.mxp` 工程文件格式规范见同目录 [ProjectFileFormat.md](ProjectFileFormat.md)（本模块的配套权威文档）；引擎侧片段/自动化/插件链机制见 [../Audio/AGENTS.md](../Audio/AGENTS.md)；插件扫描与实例化见 [../PluginHost/AGENTS.md](../PluginHost/AGENTS.md)。

## 1. 模块职责

应用入口与工程管理：进程入口与崩溃处理器安装（`Main.cpp`）、组件装配（`MixotypeApplication`）、启动状态机（`StartupSequence`）、工程生命周期（new/save/load/close/导入/导出，`ProjectManager`）。本模块是 UI 面板、RPC 方法与引擎之间的工程层纽带——所有工程级操作（撤销快照、工程目录、设备采样率切换、后台音频导入 worker）都在此协调。

**模块边界**：本模块不做音频处理（见 Audio）、不定义 RPC 协议（见 ControlAPI）、不绘制控件（见 UI）。`ProjectManager` 是 `ControlApi` 的 `project.*`/`history.*` 方法与 UI 菜单 File 动作的共同实现目标。

## 2. 文件结构（每个文件的职责）

```
src/App/
├── Main.cpp                  # 入口；静态安装 CrashHandler（最早时机，见 ../Utils/AGENTS.md §3.2）
├── MixotypeApplication.h/cpp # JUCEApplication：装配全部组件（成员即依赖图；--scan-plugins 命令行检测）
├── StartupSequence.h/cpp     # 启动状态机：音频设备→引擎→插件扫描（Timer 驱动，开屏页进度；无插件缓存时等待扫描完成，5 分钟超时防御，见 ../PluginHost/AGENTS.md §3.1）
└── ProjectManager.h/cpp      # 工程目录模式（Name.mxp + Audio/ 原件副本 + Cache/ SRC 缓存 + Peak/ 波形峰值缓存）、save/load/new/close（采样率/位深/拷贝策略元数据；closeProject 进入无工程状态）、isProjectOpen、导入（拷贝+SRC+峰值）、导出（范围/位深/采样率）、设备采样率自动切换、时长计算
```

新增 `.cpp` 必须加入 `CMakeLists.txt` 的 `target_sources()`（全局约定，见 docs/Agents.md §6）。

## 3. 关键机制

### 3.1 启动序列与组件装配

`MixotypeApplication::initialise`：检测 `--scan-plugins` 命令行（插件扫描子进程模式，纯扫描 + 写缓存 + `quit()`，见 PluginHost）；正常模式装配全部组件（AudioDeviceManager、Engine、PluginScanner/PluginFactory、ProjectManager、CommandDispatcher、JsonRpcServer、AudioMonitor——成员即依赖图，见 docs/Agents.md §3 数据流），`StartupSequence` 状态机驱动启动开屏页：音频设备 → 引擎 → 插件扫描，逐行输出到 `StartupWindow`；**启动总是执行插件扫描并等待完成才进入主界面**（`onScanFinished` 回调驱动，5 分钟超时防御——超时先进主界面，扫描完成后缓存仍会被回读）：有缓存时为**增量扫描**（子进程先加载缓存，JUCE 按文件 mtime 跳过未变插件，数秒完成）、无缓存时为首次全量扫描（见 PluginHost §3.1）。

### 3.2 工程生命周期

- **工程目录模式（v1.1）**：`.mxp` 位于工程目录根，目录内含 `Audio/`（原始素材副本，按工程设置 `copyAudioOnImport` 在导入时拷贝；保持源格式与采样率，**从不存重采样音频**）、`Cache/`（SRC 重采样缓存 `<hash>@<rate>.wav` float32；源文件变更/缓存损坏自动重转）、`Peak/`（波形峰值缓存 `<hash>@<rate>.pk`，三级逐声道 min/max 金字塔；缺失/损坏时从已载入内存的音频计算并写回）。目录布局与文件命名细节见 [ProjectFileFormat.md](ProjectFileFormat.md) §1/§6。
- 新建工程（UI 对话框：名称/位置/采样率/位深/拷贝策略）即创建目录并保存空工程；未保存工程无目录，素材就地引用绝对路径。
- 保存从引擎状态实时读取（轨道参数、片段、插件实例状态、自动化曲线），不要求传输停止；加载/导出要求传输停止。
- `closeProject()`：清理引擎（clearAllTracks + 自动化 + 传输复位）与全部工程元数据（currentFile/名称/采样率/位深/撤销栈/dirty），**不建新工程、不切换音频设备**（与 `newProject` 的关键区别）→ 进入无工程状态（§3.8）。
- 撤销/重做：基于整工程快照（60 步）；恢复复用内存中仍存活的片段音频与插件实例（§3.3）。

### 3.3 工程加载流程与撤销/重做恢复

**加载**（要求传输停止，流程与缓存语义的完整描述见 [ProjectFileFormat.md](ProjectFileFormat.md) §6）：读取工程元数据 → 尝试切换设备采样率（失败仅记日志，不中止）→ 停止并清空全部轨道（延迟回收保证音频线程安全）→ 清空自动化 → 按 `id` 重建轨道 → 插件链按 `id` 从扫描列表实例化并恢复参数/状态/旁路（**骨架恢复 + 消息线程逐个实例化**，见 Audio AGENTS §3.4——避免重型插件把打开卡在消息线程）→ 恢复片段为**骨架 clip**（音频与波形峰值由后台导入 worker 并行加载，消息线程不被音频 I/O 阻塞）→ 恢复自动化曲线 → 恢复 Transport `position`（仅在工程加载路径执行）→ 视图状态经 `viewStateApplier` 回调交给 UI。加载失败（文件损坏/插件缺失）：跳过缺失项并返回警告，不中止整个加载。

`load()` 可运行在 UI 消息线程（菜单打开）或 **RPC 线程**（`project.load`）。RPC 路径下消息线程未被占用，30Hz 片段扫描会在 `applyProjectTree` 执行期间并发启动（入队骨架、实例化插件），因此 `currentFile` 在 `applyProjectTree` **之前**发布并经 `currentFileLock` 保护、`pendingPlugins` 队列与 `importQueue` 同用锁——扫描早启动反而让加载与工程恢复并行（打开总耗时不变）。

**撤销/重做恢复（`restoreStateXml`）不走骨架路径**：恢复前把内存中仍存活的片段音频与插件实例收集为池（`RestorePool`，片段按解析后路径匹配、插件按轨道/链/插件 id 匹配），恢复时直接复用——片段带音频就绪、插件由既有实例填充（快照参数/状态应用到实例上，无需 VST3 重建），未命中的（快照新增的片段/插件）才退回骨架与延迟实例化；未匹配的插件实例经引擎 graveyard 延迟回收。工程加载（`load()`）不建池——不同工程目录下相对路径解析不一致，且插件状态以新文件为准。

**后台导入 worker**：拖放导入的骨架 clip 由 `ProjectManager` 的 **4 个后台 worker**（`ImportLoader` 多实例，非音频线程，共享队列并行处理，单文件内部仍串行）执行真实导入（拷贝原件到 `Audio/` + SRC 到播放率），完成经 `MessageManager::callAsync` 回消息线程换入数据；入队由 `scanAndEnqueueLoadingClips` 完成（编排视图 30Hz timer 调用，按 trackId+clipIndex 去重）；`loading` 是瞬态字段（不参与序列化与撤销快照）；未就绪片段数由 `getPendingClipCount` 统计，供 `project.getLoadStatus` 查询。骨架期保存/撤销不丢插件（`buildProjectTree` 对 loading 条目写暂存数据）。机制细节见 ../Audio/AGENTS.md §3.3/§3.4。

### 3.4 视图状态持久化

播放位置、时间轴缩放与轨道高度随 `.mxp` 持久化（格式见 [ProjectFileFormat.md](ProjectFileFormat.md) §2/§4 的 `duration`/`laneHeight`/`timelineZoom`/`height` 属性），但**不在撤销快照内**（快照 `buildProjectTree` 只含引擎状态——撤销/重做不移动播放头、不改变缩放与轨道高度）。

- 保存时 `viewStateBuilder` 回调可能运行在 **RPC 线程**，编排视图用 30Hz 定时器镜像到**加锁快照**供其读取。
- 加载时 `viewStateApplier` 经 `callAsync` 延迟到消息线程应用（并校验加载的文件仍是当前工程，防过期应用）。

### 3.5 采样率模型

clip 播放以**设备（播放）采样率为准**（引擎对样本 buffer 1:1 索引），因此导入/加载的音频一律 SRC 到**当前设备采样率**（4 点 Lagrange 插值，控制线程一次性离线转换；JUCE 9 的 `GenericInterpolator::process` 第 4 参数是输出样本数、返回消耗的输入数，`speedRatio = 源采样率/目标采样率`）。工程采样率是**元数据**：新建时设置、加载时自动尝试 `AudioDeviceManager::setAudioDeviceSetup` 切换设备到工程采样率（失败仅记日志，clip 仍按实际设备率 SRC，播放速度正确）。无 `sampleRate` 属性的工程文件以当前设备采样率为准。缓存读写语义（`Cache/` 文件名 = 源路径+大小+mtime 的 FNV-1a 哈希 + `@目标采样率.wav`；`Peak/` 键与 SRC 缓存相同，格式版本 2，旧 v1 跨声道聚合缓存版本不符即重新计算）见 [ProjectFileFormat.md](ProjectFileFormat.md) §6 与 ../Utils/AGENTS.md（`AudioFileUtils`/`ClipPeaks`）。

### 3.6 清理缓存（Project 菜单）

`previewUnusedFiles`/`cleanUnusedFiles` 收集**当前工程状态 + 全部 undo/redo 快照**（`captureStateXml` + 各快照 XML 解析）中的 clip 存储路径为"被引用"集合：`Audio/` 文件按解析后的绝对路径匹配，`Cache/`/`Peak/` 条目按文件名 `<hash>@<rate>` 的哈希前缀匹配（对被引用源文件计算 `AudioFileUtils::cacheKeyFor`，命中即保留、与 rate 后缀无关）。未被引用的文件被删除；UI 先预览（文件数 + 释放字节）经确认后执行，删除时**重扫**——弹窗期间新产生的快照同样受保护。要求已保存工程（无工程目录报错）；仅动磁盘，不进撤销栈、不标脏。

### 3.7 导出编排

导出选项（范围 = 全工程/循环区、位深 = 16/24/32、采样率 = 工程/自定义）的工程侧语义见 [ProjectFileFormat.md](ProjectFileFormat.md) §7；时长由 `calculateProjectLength()` 计算（最后片段结束 + 2s 尾音）。渲染机制（`rendering` 标志、渲染线程自驱 updateAutomation、实时导出环形缓冲、取消与进度）见 ../Audio/AGENTS.md §3.6；UI 导出对话框与进度窗口见 ../UI/UiDesign.md §8.5/§5.13d。

### 3.8 无工程状态

应用启动与 `closeProject()` 后处于无工程状态（`isProjectOpen() == false`，引擎保持最小态——master 总线存活、无用户轨道）。UI 侧由 `MainContent::updateLayoutForProjectState` 依此切换欢迎页/DAW 面板（见 ../UI/UiDesign.md §8.7）；RPC 的同步修改方法经 `beginUndoAction` 的无工程守卫自动失效（`isDirty()` 亦恒 false）。

## 4. 本模块的线程约束

- `ProjectManager::currentFile` 由 `currentFileLock`（CriticalSection）保护：写 = RPC 线程（project.load/save/new/close），读 = 消息线程（30Hz 片段扫描经 `resolveProjectFile`/文件夹 getter）。
- `pendingPlugins`（插件骨架队列）由 `pendingPluginsLock` 保护：写 = applyProjectTree（UI 消息线程或 RPC 线程 project.load），读 = 消息线程 30Hz 扫描（`processNextPendingPlugin` 持锁取队首）。
- `importQueue` 由 `importQueueLock` 保护：写 = 消息线程 30Hz 扫描，读 = 4 个导入 worker。
- 视图状态回调的跨线程交换见 §3.4；导出线程与消息线程的协调见 ../Audio/AGENTS.md §3.6。
- 完整线程模型总表见 docs/Agents.md §4（全局权威）。

## 5. 开发状态（已实现）

- **工程管理**：工程目录模式（新建对话框创建 `Name/` 目录并立即保存）、`.mxp` v1.2 保存/加载（v1.0/v1.1 文件向后兼容，见格式规范 §9）、基于整工程快照的撤销/重做（60 步）、未保存提示、音频导入（菜单 + 拖放 + `clip.import`）、Project 菜单（工程设置/清理缓存）、编排视图拖放为骨架 clip + 后台 worker 并行加载、撤销/重做恢复复用内存中仍存活的片段音频与插件实例、视图状态随 `.mxp` 持久化（播放位置/缩放尺度/轨道高度，不在撤销快照内）、Close Project、导出对话框、自动切换设备采样率——见 §3 各小节，格式规范见 [ProjectFileFormat.md](ProjectFileFormat.md)

## 6. 相关文档

| 文档 | 关系 |
|------|------|
| [../../docs/Agents.md](../../docs/Agents.md) | 全局工作手册：线程模型总表（§4）、全部红线（§6）、已知限制（§7.2） |
| [ProjectFileFormat.md](ProjectFileFormat.md) | `.mxp` 格式规范（本模块的配套权威文档，同目录） |
| [../Audio/AGENTS.md](../Audio/AGENTS.md) | 引擎状态、片段骨架、插件骨架恢复的引擎侧机制 |
| [../PluginHost/AGENTS.md](../PluginHost/AGENTS.md) | 插件扫描缓存与实例化（启动等待、缓存读取） |
| [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md) | `project.*`/`history.*` RPC 契约 |
| [../UI/UiDesign.md](../UI/UiDesign.md) | 导出对话框、进度窗口、欢迎页规格 |
| [../Utils/AGENTS.md](../Utils/AGENTS.md) | `AppSettings`/`AppDirectory`、音频加载与峰值缓存（`AudioFileUtils`/`ClipPeaks`）、日志（`MIXO_LOG`） |
