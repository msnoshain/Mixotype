# PluginHost 模块指南（插件扫描与实例化）

> 本文件是 `src/PluginHost/` 模块的工作手册：模块职责、文件结构、关键机制与开发状态，是**本模块代码的权威说明**。改动本模块前必读。
> 全局约定（三类线程总表、全部红线、构建、已知限制）见 [../../docs/Agents.md](../../docs/Agents.md)；插件链的图侧机制（包装节点/旁路/延迟补偿）见 [../Audio/AGENTS.md](../Audio/AGENTS.md) §3.4；插件骨架恢复的工程侧流程见 [../App/AGENTS.md](../App/AGENTS.md) §3.3；`plugin.*` RPC 契约见 [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md) §6.6。

## 1. 模块职责

VST3 插件扫描与实例化：子进程扫描（崩溃隔离）、XML 缓存与黑名单（dead man's pedal）、按路径/ID/描述实例化（`PluginFactory`）、SEH 保护的扫描入口。本模块向引擎（Track 插件链）、工程加载（骨架恢复）与 RPC（`system.getPluginList`/`system.rescanPlugins`）提供服务。

**模块边界**：本模块不持有插件链（实例由 Track 持有，见 Audio AGENTS §3.4）；不做插件参数读写（经 `AudioProcessor` 参数树，宿主标准行为）；不绘制插件编辑器（见 ../UI/UiDesign.md §5.13b）。

## 2. 文件结构（每个文件的职责）

```
src/PluginHost/
├── PluginScanner.h/cpp       # 插件发现：子进程扫描 + XML 缓存 + 黑名单
├── PluginFactory.h/cpp       # 插件实例化（按路径/ID/描述；内部处理消息线程跳转与超时防御）
└── ScanProtector.cpp         # SEH 保护的扫描入口（子进程内；POSIX 平台为空实现）
```

新增 `.cpp` 必须加入 `CMakeLists.txt` 的 `target_sources()`（全局约定，见 docs/Agents.md §6）。

## 3. 关键机制

### 3.1 插件扫描（子进程 + SEH + 黑名单）

- **为什么子进程**：本机 39 个 VST3 包中部分插件（如 Overloud Gem Comp670）扫描时会崩溃**甚至损坏宿主堆**（SEH 只能捕获异常本身，无法挽回堆损坏）。进程内扫描会反复崩溃宿主。
- 主进程启动：先加载 `plugin-list.xml` 缓存，然后**总是**派生 `Mixotype.exe --scan-plugins` 子进程执行扫描（`PluginScanner::startBackgroundScan()`），完成后消息线程回读缓存（`loadCachedList` + `onScanFinished` 回调）。
- **增量扫描**：子进程扫描前先加载缓存（`MixotypeApplication::initialise` 的 `--scan-plugins` 分支调用 `loadCachedList()`）——`PluginDirectoryScanner::scanNextFile(true)` 对已缓存且文件 mtime 未变的插件直接跳过（`KnownPluginList::isListingUpToDate`），只实例化验证**新文件/变更文件**。因此启动增量扫描数秒完成（新装插件/拷贝自产插件到程序目录 `plugins/` 后重启即被发现），无需全量重扫；无缓存时为首启全量扫描（实测约 220s，~470 插件，含 WaveShell 等大包）。
- **默认扫描路径**（`PluginScanner::getDefaultScanPaths()`，扫描与 Preferences > Plugins UI 共用同一来源）：系统 VST3 标准位置（Windows：`C:\Program Files\Common Files\VST3` 与 `%APPDATA%\VST3`；macOS：`~/Library/Audio/Plug-Ins/VST3` 与 `/Library/Audio/Plug-Ins/VST3`——macOS 分支在 `#if JUCE_MAC` 内，因 `globalApplicationsDirectory`/`userApplicationDataDirectory` 在 macOS 解析为 `/Applications` 与 `~/Library/Application Support`，照搬 Windows 路径会扫到 0 个插件）+ **程序目录 `plugins/`**（自产插件，构建后部署，见 [../../plugins/AGENTS.md](../../plugins/AGENTS.md) §3.1）。默认路径在 Preferences 中**不可移除**（defaults 段无 Remove 动作），仅用户自定义路径可删。扫描子进程与主进程走同一路径集合。macOS 已知问题：Waves Shell 在扫描期死锁（子进程主线程阻塞在 `dlopen`，Waves 后台线程互等主线程），只影响子进程，宿主经 5 分钟开屏超时正常进主界面；详见 docs/DevelopmentEnvironment.md §7。
- 子进程：`MixotypeApplication::initialise` 检测命令行 → 纯扫描 + 写缓存 + `quit()`。
- **SEH 保护**（`ScanProtector.cpp`）：`__try/__except` 包住扫描循环（独立函数避免 C++ 对象展开限制），插件崩溃时跳过剩余扫描但仍写已得结果。
- **dead man's pedal**：`plugin-scan-deadman.txt` 记录崩溃插件，下次扫描将其排到最后重试。
- **单实例检测**：`moreThanOneInstanceAllowed()` 对 `--scan-plugins` 返回 true（否则子进程会被 JUCE 单实例机制拦截，initialise 不执行——缓存永远不生成）。
- 扫描缓存/黑名单文件固定在**程序目录**（`plugin-list.xml`、`plugin-scan-deadman.txt`，`getAppDirectory` 模式，见 ../Utils/AGENTS.md）——勿改回用户目录。
- 平台差异：`ScanProtector` 有 `#if defined(_WIN32)` SEH 路径 + POSIX 无保护路径——扫描始终在子进程，插件崩溃只影响子进程，两种平台宿主行为一致。Linux 下扫描崩溃跳过（子进程死亡，下次扫描重试）。
- **启动等待**：开屏页（`StartupSequence`，见 ../App/AGENTS.md §3.1）**总是**等待扫描完成才进入主界面（`onScanFinished` 回调驱动，5 分钟超时防御——超时先进主界面，扫描完成后缓存仍会被回读）。已知限制见 docs/Agents.md §7.2。

### 3.2 插件实例化（线程规则与超时防御）

- **创建必须发生在消息线程**（JUCE VST3 硬性要求：`VST3PluginInstance::initialise` 含 `JUCE_ASSERT_MESSAGE_THREAD`，VST3 规范规定初始化函数仅可在消息线程调用）。`PluginFactory::createPlugin` 内部处理线程跳转：非消息线程（RPC）调用时 `callAsync` 委托消息线程执行并同步等待（堆上等待状态 + 30s 超时防御，超时返回 nullptr 但任务仍会完成——与 `runTopologyUpdate` 同模式）；消息线程（UI）调用直接执行。**禁止**用后台线程创建插件后让消息线程等待其结果（互等会死锁卡死程序）。
- 实例销毁在控制线程；add/remove 后必须经 `runTopologyUpdate` 重建图（图侧规则见 ../Audio/AGENTS.md §3.1）。
- 插件实例由 Track 持有（controlLock），图内经 `PluginProcessorNode` 包装；旁路标志随实例延迟回收。细节见 ../Audio/AGENTS.md §3.4。

## 4. 本模块的线程约束

- 扫描子进程独立进程（不共享内存）；主进程侧仅在消息线程回读缓存。
- 实例创建必须消息线程（§3.2）；实例销毁在控制线程；音频线程从不触碰本模块对象（经图节点间接访问实例）。
- 完整线程模型总表见 docs/Agents.md §4（全局权威）。

## 5. 开发状态（已实现）

- **插件宿主**：VST3 扫描（子进程 + 缓存 + 黑名单）、加载、参数读写、旁路（host 与插件内部旁路是同一属性、双向联动）、链内排序、浮动编辑器；工程打开插件延迟实例化（骨架恢复 + 消息线程逐个换入）；插件延迟补偿（有效延迟 + 延迟线对齐 + 防御性扫描）——见 §3 与 ../Audio/AGENTS.md §3.4

## 6. 相关文档

| 文档 | 关系 |
|------|------|
| [../../docs/Agents.md](../../docs/Agents.md) | 全局工作手册：线程模型总表（§4）、全部红线（§6）、已知限制（§7.2） |
| [../Audio/AGENTS.md](../Audio/AGENTS.md) | 插件链图侧机制（§3.4）、延迟补偿 |
| [../App/AGENTS.md](../App/AGENTS.md) | 启动等待（§3.1）、插件骨架恢复（§3.3） |
| [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md) | `system.*`/`plugin.*` RPC 契约 |
| [../Utils/AGENTS.md](../Utils/AGENTS.md) | `AppDirectory`（程序目录解析，扫描缓存/黑名单落位） |
