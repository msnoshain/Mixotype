# DevelopmentEnvironment.md — 开发环境配置

> 本文档是开发环境与工具链的唯一权威：工具链版本、CMake 使用方式、JUCE 模块与编译定义、JUCE 9 API 差异、已知环境问题与修补。构建命令（Windows/Linux）见 [Agents.md](Agents.md) §5；全部红线见 Agents.md §6。

---

## 目录

1. [工具链](#1-工具链)
2. [CMake 使用方式](#2-cmake-使用方式)
3. [VS 2026 工作负载](#3-vs-2026-工作负载)
4. [JUCE 模块](#4-juce-模块)
5. [JUCE 9 API 差异（完整清单）](#5-juce-9-api-差异完整清单)
6. [编译定义](#6-编译定义)
7. [已知环境问题与修补](#7-已知环境问题与修补)
8. [跨平台构建参考](#8-跨平台构建参考)

---

## 1. 工具链

| 工具 | 版本 | 路径 |
|------|------|------|
| Visual Studio | 2026 (18.x) Community | `D:\Program Files\Microsoft Visual Studio\18\Community` |
| MSVC 编译器 | 19.51.36252.0 | `D:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\cl.exe` |
| CMake | 4.3.1-msvc1 | `D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe` |
| Windows SDK | 10.0.26100.0 | 系统默认 |
| Git | 2.33.0 | 系统 PATH |
| JUCE | 9（仓库 main 分支） | `src/ThirdParty/JUCE` |

## 2. CMake 使用方式

配置命令见 [Agents.md](Agents.md) §5。参数说明：

- `-B build` — 构建目录为 `build/`
- `-G "Visual Studio 18 2026"` — 使用 VS 2026 生成器
- `-A x64` — 目标架构 x64
- **并行编译（MSVC `/MP`）** — Mixotype 目标已启用 cl `/MP`（CMakeLists.txt，MSVC 分支，勿移除）。原因：全部编译单元（应用源码 + JUCE 模块 unity 编译单元，共 96 个）都在同一个 MSBuild 工程内，而 MSBuild 在单个工程内默认**串行**调用 cl.exe（`cmake --build --parallel` 只并行工程级任务，单工程下实测无效甚至更慢）。`/MP` 按逻辑核心数并行编译，本机（6 核）实测：头文件改动重编译（~28 个 TU）267s → 100s，全量 Debug 重建 672s → 257s（均约快 2.6 倍）。注意：`/MP` 与 `/Yc`（预编译头创建）互斥——本目标不要加预编译头，除非先移除 `/MP`

输出目录：`build/Mixotype_artefacts/Debug|Release/Mixotype.exe`

## 3. VS 2026 工作负载

已安装组件：

- **使用 C++ 的桌面开发**（Desktop development with C++）
  - MSVC v143 - VS 2026 C++ x64/x86 生成工具
  - Windows 11 SDK (10.0.26100.0)
  - C++ CMake tools for Windows
  - C++ 核心功能

## 4. JUCE 模块

JUCE 作为源码**vendor 进主仓库 git 跟踪**（`src/ThirdParty/JUCE/`，固定于某 master 提交，含四处修补——CMake 兼容、`StoredMemoryFonts` 退出崩溃、SIMD int64 特化与 Win32 非客户区点击键盘焦点，见 §7；非 git submodule），通过 `add_subdirectory(src/ThirdParty/JUCE)` 集成。使用的模块：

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

## 5. JUCE 9 API 差异（完整清单）

**写码前先 grep 本地 JUCE 头确认签名**（`src/ThirdParty/JUCE/`）。JUCE 9 已移除/变更的 API：

- 无 `GainProcessor`（增益用 `dsp::Gain`）
- 无 `AudioProcessor::setBypassed`（宿主侧旁路走 `processBlockBypassed()`，见 src/Audio/AGENTS.md §3.4）
- 无 `AudioProcessor::prepare()`（用 `prepareToPlay`）
- 无 `DocumentWindow::deleteThisWindow`（JUCE 9 改自动销毁语义）
- 无 `Component::onMouseDown`（用 `mouseDown` 虚函数）
- `addDefaultFormats()` 已删除——用 `addDefaultFormatsToManager`
- `getMenuForIndex` 带菜单名参数
- `AudioFormatWriter::write` 是 int 版（float 用 `writeFromFloatArrays`）
- `Array::sort` 不收 lambda
- `GenericInterpolator::process` 第 4 参数是输出样本数、返回消耗的输入数（`speedRatio = 源采样率/目标采样率`）
- **`File::createOutputStream()` 打开即追加**（`OPEN_ALWAYS` + 指针移到文件尾，不截断）——覆盖写文件（缓存重写/离线渲染/导出目标）前必须先 `deleteFile()`；原子覆盖用 `replaceWithText`/`replaceWithData`（临时文件+改名），追加用 `appendText`

## 6. 编译定义

| 宏 | 值 | 说明 |
|----|-----|------|
| `JUCE_WEB_BROWSER` | 0 | 禁用内嵌浏览器 |
| `JUCE_USE_CURL` | 0 | 禁用 CURL |
| `JUCE_VST3_HOST` | 1 | 启用 VST3 宿主 |
| `JUCE_PLUGINHOST_VST3` | 1 | 启用 VST3 插件加载 |
| `JUCE_PLUGINHOST_AU` | 0 | 禁用 AU（仅 macOS） |
| `JUCE_PLUGINHOST_VST2` | 0 | 禁用 VST2（需额外授权） |

## 7. 已知环境问题与修补

**C 语言支持**：JUCE 要求项目声明 C 语言支持，否则配置阶段报错 `A C compiler is required to build targets that depend on JUCE`。修复：`project(Mixotype VERSION 0.1.0 LANGUAGES C CXX)`。

**JuceHeader.h 未生成**：如果编译报错 `无法打开包括文件: "JuceHeader.h"`，检查 CMakeLists.txt 是否调用了 `juce_generate_juce_header()`。

**C4819 编码警告**：JUCE 源码中的 harfbuzz 库包含非 ASCII 字符，编译时产生 C4819 警告。此警告可忽略，不影响构建结果。

**源码编码（/utf-8）**：Mixotype 目标已启用 MSVC `/utf-8`。原因：MSVC 默认按系统代码页（中文系统为 GBK）解读无 BOM 的 UTF-8 源文件，中文注释的字节序列可能被误配成 DBCS 双字节而吞掉换行，导致注释"吃掉"下一条语句，报 C2447"缺少函数标题"。`/utf-8` 同时设定源/执行字符集，中文注释与中文 `juce::String` 字面量（JUCE 按 UTF-8 解读 `const char*`）均正确。**勿移除该选项**；若新建 CMake 目标，同样需要它。

**CMake 4.x 与 JUCE 版本文件不兼容**：CMake 4.3 移除了 `write_basic_package_version_file` 的 `COMPATIBILITY ExactVersion` 值，而 vendored JUCE 的 `CMakeLists.txt`（`src/ThirdParty/JUCE/CMakeLists.txt:143`）原样使用会在首次配置或 CMakeLists 变更后重新配置时报错 `Bad COMPATIBILITY value`。**修补方式：该文件改用 `SameMajorVersion`**（版本门控语义不变）。升级 JUCE 后需重新应用此修补。

**JUCE 内存字体注册表单例退出时崩溃（`StoredMemoryFonts`）**：`src/ThirdParty/JUCE/modules/juce_graphics/fonts/juce_Typeface.cpp` 的 `StoredMemoryFonts::get()` 采用**有意泄漏**（`new StoredMemoryFonts()` 堆分配、不销毁），保证单例存活期覆盖所有 token 擦除；运行时行为不变（进程级单例，泄漏一个空 list 无影响）。原因：函数内静态对象（内部 `std::list` 保存内存字体的注册 token）与应用侧命名空间级静态缓存（`UI/MixotypeLookAndFeel.cpp` 的 `misansRegular`/`misansBold`，静态初始化期构造，退出时晚于运行期构造的单例析构）存在析构顺序冲突——静态析构阶段释放最后一引用 → `CachedTypefaces::~CachedTypefaces` → 对已销毁的 list 执行 `erase` → MSVC Debug 断言 **"list erase iterator outside range"**（实测崩溃栈：`initterm_e` → `misansBold` 析构 → `StoredMemoryFonts::remove`）。**升级 JUCE 后需重新应用此修补**；同模式隐患（函数内静态 `std::list` + 析构期 erase）在 `juce_GraphicsContext.cpp` 的 `GlyphCacheRegistry` 同样存在，若升级后出现同类退出断言，按同一方式修补。

**Win32 非客户区点击后键盘焦点丢失**：`src/ThirdParty/JUCE/modules/juce_gui_basics/native/juce_Windowing_windows.cpp` 的 `Win32ComponentPeerImpl::onNcLButtonDown` 新增焦点恢复。原因：点击自定义标题栏/窗体按钮/缩放边缘（非客户区）激活窗体时，`WM_MOUSEACTIVATE`+`WM_SETFOCUS` 会把焦点更新**推迟到下一个客户区鼠标事件**（`handleSetFocus`，见 `WM_SETFOCUS` 分支的 `gotMouseActivate` 判定），而非客户区点击永远不会产生客户区事件——于是焦点恢复永不执行，窗体无任何组件持有键盘焦点，JUCE 的按键路由（经 `Component::currentlyFocusedComponent`）全部失效，快捷键需再点击任意控件才恢复。**修补方式**：`onNcLButtonDown` 开头在 `mouseActivateFlags == (gotMouseActivate | gotSetFocus)`（本次点击确实激活了窗体）时立即 `handleSetFocus()` 并清零标志——与客户区点击路径行为一致（恢复失焦前最后聚焦的组件）。仅 Windows 平台受影响（Linux/macOS 无此推迟机制）。**升级 JUCE 后需重新应用此修补**。

**JUCE SIMD int64 特化缺失（Linux LP64 编译失败）**：`src/ThirdParty/JUCE/modules/juce_dsp/native/juce_SIMDNativeOps_sse.h` 与 `juce_SIMDNativeOps_avx.h` 的 `SIMDNativeOps<int64_t>`/`SIMDNativeOps<uint64_t>` 特化以 C `int64_t` 为键，而 JUCE 的 `juce::int64` 在非 MSVC 平台定义为 `long long`（`juce_core/maths/juce_MathsFunctions.h`）。MSVC（LLP64）下 `int64_t == long long` 恰好匹配；Linux LP64 下 `int64_t == long` ≠ `long long`，任何 `SIMDRegister<juce::int64>` 实例化（`Track`/`Engine`/`ProjectManager` 的 `juce::int64` 用法）报 `invalid use of incomplete type 'SIMDNativeOps<long long>'`。**修补方式**：两文件 `namespace juce::dsp` 结束前新增 `SIMDNativeOps<long long>`/`<unsigned long long>` 继承别名特化（`#if ! defined (_MSC_VER)` 守卫，LLP64 无需）。**升级 JUCE 后需重新应用此修补**。

**`ProjectManager::exportAudio` 不提供默认实参（GCC 编译要求）**：`ExportOptions` 是含默认成员初始化器的嵌套聚合，GCC（区别于 MSVC）拒绝在包含类内值初始化它（"default member initializer required before the end of its enclosing class"）。全部调用点显式传参（见 src/Audio/AGENTS.md §3.6）；如需省略 `options` 的调用形式，改用重载而非默认实参。

**JUCE `extras/Build` 曾被 `.gitignore` 误忽略（全新 clone 无法配置）**：根 `.gitignore` 的 `build/` 模式**没有前导斜杠**，因此匹配任意层级的 `build` 目录——vendored JUCE 的 CMake 辅助目录 `src/ThirdParty/JUCE/extras/Build/`（`juce_add_gui_app`/`JUCEHelperTargets.cmake` 等都在那里）被一起忽略，从未入库。Windows 开发机上是手工拷贝 JUCE 源码带入的（本地未跟踪文件），所以从未暴露；任何全新 clone 首次配置即报 `include could not find requested file: extras/Build/CMake/JUCEModuleSupport.cmake`（macOS/Linux 复现）。**修补方式**：根 `.gitignore` 增加否定规则 `!src/ThirdParty/JUCE/extras/Build/`（不能改成锚定的 `/build/`——`plugins/build` 等嵌套构建目录仍要靠该模式忽略），并把该目录补入 git 跟踪（与 vendored JUCE 其余部分同源：官方 tag 9.0.0，无本地改动）。

**macOS 平台构建**：实测验证于 Apple Silicon（macOS 15.5 + Xcode Command Line Tools AppleClang 17.0.0 + CMake 4.4.4，生成器 `Unix Makefiles`，87 个编译单元全量 Debug 约 2 分钟）；构建命令与产物见 [Agents.md](Agents.md) §5。macOS 侧观察：

- **JUCE 调试断言可见**：JUCE Debug 构建的 `jassert` 在 macOS 直接打到 stderr（MSVC 下只进调试器输出窗口，所以同类问题在 Windows 上长期不可见）。冒烟时 stderr 出现 `NormalisableRange` 断言 spam，根因是 `ArrangementView::maxZoomSpp()` 的守卫 `zoomFitSpp > 0.0` 无法区分"预布局回退值"（恰等于 `minSamplesPerPixel`）与真实拟合值，导致底部缩放滑块范围退化为 `[1, 1]`、 skew 中点落到范围外（已修：改为 `> minSamplesPerPixel`，恢复 `maxSamplesPerPixel` 回退语义）。
- **默认 VST3 扫描路径曾只有 Windows 两份**：`getSpecialLocation(globalApplicationsDirectory)`/`userApplicationDataDirectory` 在 macOS 解析为 `/Applications` 与 `~/Library/Application Support`，扫不到任何插件（macOS 首启扫描"0 plugins"）。已补 macOS 标准位置 `~/Library/Audio/Plug-Ins/VST3` 与 `/Library/Audio/Plug-Ins/VST3`（与 JUCE 自家 `juce_audio_processors_headless` 的默认值一致，该模块本工程未链接）。
- **Waves Shell 在 macOS 扫描期死锁**：本机实测扫描 `WaveShell1-VST3` 时子进程主线程阻塞在 `dlopen`，Waves 的 `MainThreadFriendlyMutex` 后台线程互等主线程，扫描永不返回（14 分钟仍卡住）。只影响扫描子进程，宿主经 5 分钟开屏超时防御正常进入主界面（插件列表为空，扫描结束后缓存仍会被回读）。属第三方插件问题，非本项目缺陷；Windows 上同包可正常扫完（~220s 全量含 WaveShell）。规避：在 Preferences > Plugins 移除该路径，或暂时重命名/移走 Waves shell。

**Linux 平台构建**：实测验证于 WSL2 Ubuntu 22.04（GCC 11.4 + CMake 3.22 + Ninja）；构建命令与依赖见 [Agents.md](Agents.md) §5。项目源码侧的平台守卫：`CrashHandler`（`#ifdef _WIN32`，POSIX 空实现）、`ScanProtector`（`#if defined(_WIN32)` SEH 路径 + POSIX 无保护路径——扫描始终在子进程，插件崩溃只影响子进程，两种平台宿主行为一致）。Linux 下无崩溃报告（POSIX 分支为空实现）与扫描崩溃跳过（子进程死亡，下次扫描重试）。

## 8. 跨平台构建参考

| 平台 | 命令 |
|------|------|
| Windows | 见 [Agents.md](Agents.md) §5 |
| macOS | 见 [Agents.md](Agents.md) §5（`Unix Makefiles` / `Xcode` 生成器均可） |
| Linux (Ubuntu/Debian) | 见 [Agents.md](Agents.md) §5 |

### 8.1 自产插件工程（plugins/，独立 CMake 工程）

插件工程与 DAW 构建互不影响，复用同一份 vendored JUCE（`src/ThirdParty/JUCE`，含本文件 §7 的全部修补）。完整指南见 [../plugins/AGENTS.md](../plugins/AGENTS.md)。

```powershell
# Windows（默认 VST3 + Standalone）
& $cmake -S plugins -B plugins/build -G "Visual Studio 18 2026" -A x64
& $cmake --build plugins/build --config Debug
```

- 构建格式由 `MIXO_PLUGIN_FORMATS` 选项控制（默认 `VST3;Standalone`）；**AU/AUv3 只能在 macOS 构建**（`.component` 为苹果产物），macOS 上覆盖：`-DMIXO_PLUGIN_FORMATS="VST3;AU;Standalone"`，代码零改动。
- 产物：`plugins/build/MixoGain_artefacts/Debug/VST3/MixoGain.vst3` 与 `.../Standalone/MixoGain.exe`（Debug 构建）。
