# Utils 模块指南（通用工具）

> 本文件是 `src/Utils/` 模块的工作手册：模块职责、文件结构、关键机制与红线，是**本模块代码的权威说明**。改动本模块前必读。
> 全局约定（三类线程总表、全部红线、构建、已知限制）见 [../../docs/Agents.md](../../docs/Agents.md)；界面国际化规范（字符串接入/翻译表/语言切换/新增语言）的配套权威文档是 [I18n.md](I18n.md)（同目录）；音频引擎对工具的使用语义见 [../Audio/AGENTS.md](../Audio/AGENTS.md)。

## 1. 模块职责

跨模块通用工具：并发原语（lock-free 命令队列、SPSC 环形缓冲）、音频文件加载与波形峰值缓存（`AudioFileUtils`/`ClipPeaks`）、离线内容处理（`TimeStretch`/`PitchShift`）、轨道配色派生（`TrackColor`）、应用设置与目录解析（`AppSettings`/`AppDirectory`）、日志与崩溃捕获（`AppLogger`/`CrashHandler`）、国际化实现（`I18n`）、数值换算（`GainConversions`/`LevelDetector`）。

**模块边界**：本模块不依赖 UI 与引擎——供 App/Audio/ControlAPI/UI 各模块共享的纯工具层（`I18n` 是唯一例外：它服务 UI，但实现独立于 UI 组件树）。

## 2. 文件结构（每个文件的职责）

```
src/Utils/
├── AudioCommandQueue.h       # lock-free 命令队列（MPSC，规格见 §3.1）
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
├── AppLogger.h/cpp           # 文件日志（轮转，MIXO_LOG）
├── GainConversions.h         # dB 对数刻度转换（推子/电平表/自动化共用）
├── LevelDetector.h           # 电平表窗口 RMS 检测（逐 block 逐声道，实时安全）
└── CrashHandler.h/cpp        # 纯 Win32 崩溃捕获（minidump+符号栈；POSIX 空实现）
```

新增 `.cpp` 必须加入 `CMakeLists.txt` 的 `target_sources()`（全局约定，见 docs/Agents.md §6）。

## 3. 关键机制

### 3.1 lock-free 命令队列（`AudioCommandQueue.h`）

- **MPSC**：多个生产者（RPC/UI 线程）用一把小互斥锁串行 append（消费者永不等锁）；单个消费者（音频线程）免锁，用 SPSC 原子握手（writePos/readPos，release/acquire 序）。
- 槽位 `AudioCommand` 含 `juce::String`：消费者**move** 出 String（指针窃取，零分配）；槽的旧 String 由下一个生产者覆盖时析构（生产者侧）。
- 满则丢弃并记日志（容量 256，自动化命令频率极低）。
- `Engine::drainCommandQueue` 在每个 block 起始调用（传输停止时也排空，保证停止状态下的曲线编辑立即生效，见 ../Audio/AGENTS.md §3.5）。

### 3.2 日志与崩溃捕获

- **AppLogger**（`MIXO_LOG` 宏）：带时间戳写 `<exe>/logs/mixotype-<时间戳>.log`，保留 5 个。仅消息/控制线程调用（音频线程禁止 I/O）。
- **CrashHandler**：`main` 前静态安装（纯 Win32，不依赖 JUCE，静态初始化期崩溃也能捕获）。未处理异常时写：
  - `<exe>/crashes/mixotype-<时间戳>.txt` — 异常码/地址/模块偏移/**StackWalk64+SymFromAddr 符号化调用栈**/线程 ID
  - `.dmp` — MiniDumpWriteDump 迷你转储
  - 处理器自身防重入（`TerminateProcess` 兜底）。
- 崩溃调试流程：读 .txt 的符号栈定位 → 必要时用 .dmp 深挖。
- 日志/崩溃目录固定在程序目录（`getAppDirectory` 模式），勿改回用户目录。

### 3.3 其他工具要点

- `AudioFileUtils`：SRC 用 4 点 Lagrange（控制线程一次性离线转换；JUCE 9 的 `GenericInterpolator::process` 第 4 参数是输出样本数、返回消耗的输入数，`speedRatio = 源采样率/目标采样率`）；`Cache/` 文件名 = 源路径+大小+mtime 的 FNV-1a 哈希 + `@目标采样率.wav`（哈希含 mtime，源文件变更即失效）；缓存读写经文件级锁串行化（并行导入 worker 处理同一源文件的多个 clip 时不得交错写坏缓存条目）。文件写入遵守 `File::createOutputStream()` 打开即追加的 JUCE 9 语义（覆盖写前先 `deleteFile()`；原子覆盖用 `replaceWithText`/`replaceWithData`）——见 docs/Agents.md §6。
- `ClipPeaks`：三级逐声道 min/max 金字塔（块 256/4096/65536 采样、声道主序交错，键与 SRC 缓存相同）——编排视图按当前缩放选最粗且块 ≤ 1 像素的层级、每像素列读 1–16 块（立体声拆分视图取指定声道偏移，单声道视图跨声道聚合）；加载/导入时读缓存或从已载缓冲计算并写盘；撤销/重做恢复复用内存中 peaks，仅未命中片段读盘。格式版本 2：旧 v1（跨声道聚合）缓存版本不符即重新计算。
- `I18n`：`lang/` 目录扫描推导可用语言、翻译表安装为当前映射、系统语言默认检测；语言设置存 `AppSettings::language`（preferences.xml）。**新增语言**流程与 `knownLanguages` 表的 UTF-8 字面量陷阱见 [I18n.md](I18n.md) §4。
- `GainConversions`：dB 对数刻度与线性增益的互逆转换（`gainToNormalized`/`normalizedToGain`，互逆性是硬性约束）——推子/电平表/自动化曲线共用同一映射。
- `LevelDetector`：逐 block 逐声道窗口 RMS + 20ms 单极点平滑（实时安全，供 `TrackBaseNode`/master 电平表与偏好设置输入电平表）。

## 4. 本模块的线程约束

- 命令队列与环形缓冲是**实时安全**原语：音频线程侧免锁、零分配（消费者 move 出 String；环形缓冲预分配）。
- `MIXO_LOG` 仅消息/控制线程调用；`CrashHandler` 静态安装顺序勿动（`Main.cpp`）。
- 音频线程禁用本模块中任何会分配/加锁/I/O 的路径（文件加载、日志、峰值生成均在控制线程）。
- 完整线程模型总表见 docs/Agents.md §4（全局权威）。

## 5. 相关文档

| 文档 | 关系 |
|------|------|
| [../../docs/Agents.md](../../docs/Agents.md) | 全局工作手册：线程模型总表（§4）、全部红线（§6）、已知限制（§7.2） |
| [I18n.md](I18n.md) | **界面国际化唯一权威**（同目录）：字符串接入/翻译表/语言切换/新增语言 |
| [../Audio/AGENTS.md](../Audio/AGENTS.md) | 命令队列消费方（§3.5）、片段内容处理（§3.3）、电平表接入（§3.1） |
| [../App/AGENTS.md](../App/AGENTS.md) | `AppSettings`/`AppDirectory`/导入 worker 的使用方（§3.3/§3.5） |
| [../ControlAPI/AGENTS.md](../ControlAPI/AGENTS.md) | `RingBuffer` 的使用方（音频监听，§3.2） |
| [../UI/AGENTS.md](../UI/AGENTS.md) | `ClipPeaks`/`TrackColor`/`GainConversions`/`LevelDetector` 的 UI 使用方 |
