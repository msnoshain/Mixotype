# plugins 模块指南（自产音频插件）

> 本文件是 `plugins/` 的工作手册：模块职责、目录结构、构建方式、格式策略与开发约定，是**本模块代码的权威说明**。改动本模块前必读。
> 全局约定（三类线程总表、全部红线、构建、已知限制）见 [../docs/Agents.md](../docs/Agents.md)；开发环境与工具链见 [../docs/DevelopmentEnvironment.md](../docs/DevelopmentEnvironment.md)。

## 1. 模块职责

Mixotype 自产的第一方音频插件（参数 EQ、压缩器、限制器、增益等），基于 JUCE `AudioProcessor` 框架开发，编译为 VST3 / Standalone（macOS 上可加 AU）等格式交付。插件是**独立产品**：独立 CMake 工程、独立构建产物、独立发布，不依赖 DAW 本体的源码（仅共享 vendored JUCE）。

**模块边界**：本模块不修改 DAW 源码；DAW 通过既有插件扫描管线（`src/PluginHost`）加载自产 VST3，两者在构建期互不耦合。插件 UI 不依赖 DAW 的 `MixotypeLookAndFeel`（样式自成体系，见 §4）。

## 2. 目录结构（每个文件的职责）

```
plugins/
├── CMakeLists.txt          # 独立 CMake 工程：juce_add_plugin 多目标；FORMATS 由选项控制
├── AGENTS.md               # 本指南
├── common/                 # 跨插件共享代码：ui/MixoKnob（系列标准旋钮控件），见 common/AGENTS.md
├── MixoGain/               # MixoGain 示例插件（增益，验证构建链路）
├── ProtoEQ/                # ProtoEQ 参数均衡器（Pro-Q 风格，10 频段，见 ProtoEQ/README.md）
├── ProtoComp/              # ProtoComp 压缩器（预留）
└── ProtoL/                 # ProtoL 限制器（预留）
```

每个插件目录内的文件职责（以 MixoGain/ 为例）：

```
plugins/MixoGain/
├── PluginProcessor.h/cpp   # AudioProcessor 子类：参数（APVTS）+ DSP 处理 + 状态存取
└── PluginEditor.h/cpp      # AudioProcessorEditor 子类：插件界面
```

新增 `.cpp` 必须加入 `plugins/CMakeLists.txt` 对应目标的 `target_sources()`（全局约定，docs/Agents.md §6）。

## 3. 构建

独立于 DAW 构建（不改变 DAW 的 `build/`）。CMake 用完整路径调用（未入 PATH）：

```powershell
$cmake = "D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

# 配置 + 构建（Windows 默认出 VST3 + Standalone）
& $cmake -S plugins -B plugins/build -G "Visual Studio 18 2026" -A x64
& $cmake --build plugins/build --config Debug
```

产物：`plugins/build/MixoGain_artefacts/Debug/VST3/MixoGain.vst3` 与 `.../Standalone/MixoGain.exe`。

### 3.1 构建后部署与验证（本地验证流程）

插件构建完成后，把 VST3 拷贝到主程序 Debug 目录下的 `plugins/` 路径（不存在则创建），然后启动主程序验证插件运行效果：

```powershell
# 1. 拷贝 VST3 到主程序 Debug 目录下的 plugins/（无则创建）
$dest = "build/Mixotype_artefacts/Debug/plugins"
New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item -Recurse "plugins/build/MixoGain_artefacts/Debug/VST3/MixoGain.vst3" $dest

# 2. 启动主程序验证
& "build/Mixotype_artefacts/Debug/Mixotype.exe"
```

**默认扫描**：主程序默认扫描路径包含**程序目录 `plugins/`**（`PluginScanner::getDefaultScanPaths()`，与系统 VST3 标准位置并列，Preferences 中不可移除），且**启动总是执行插件扫描**（有缓存为增量扫描——mtime 未变的插件跳过，数秒完成）——拷贝后**重启主程序即自动发现**自产插件，无需手动 rescan 或添加搜索目录。扫描机制详见 [../src/PluginHost/AGENTS.md](../src/PluginHost/AGENTS.md) §3.1。

**格式策略**（`MIXO_PLUGIN_FORMATS` 选项，默认 `VST3;Standalone`）：

| 格式 | 平台 | 说明 |
|------|------|------|
| VST3 | Win/macOS/Linux | 跨平台主格式；DAW 宿主扫描 `C:\Program Files\Common Files\VST3` 与 `%APPDATA%\VST3` |
| Standalone | 全平台 | 独立宿主 exe，开发调试用 |
| AU / AUv3 | 仅 macOS | `.component` 是苹果产物，**只能在 macOS 构建**：`-DMIXO_PLUGIN_FORMATS="VST3;AU;Standalone"`，代码零改动 |
| AAX | Win/macOS | 需 Avid SDK（专有授权），不进基础范围 |
| LV2 | 主要 Linux | JUCE 标记 experimental |

同一份源码按平台换 FORMATS 即出多格式——这是"多格式"的常规做法，无需平台条件编译。

## 4. 开发约定（插件侧红线）

- **实时安全**（docs/Agents.md §6.1 同款）：`processBlock` 零分配、零锁、零 I/O；DSP 对象在 `prepareToPlay` 里 `prepare`，参数用 `AudioProcessorValueTreeState` + `getRawParameterValue` 缓存指针（音频线程免锁读）。
- **参数变化平滑**：连续参数（增益/频率等）经 `dsp::Gain`/`SmoothedValue` 等内置平滑，避免步进爆音。
- **UI 状态投影**（docs/Agents.md §2 约定 4）：控件经 `SliderAttachment`/`ButtonAttachment` 等与参数树双向同步——宿主/RPC/自动化改参数后控件必须自动更新，不得只回写不回读。
- **插件 UI 样式**：插件是独立产品，不引用 DAW 的 `MixotypeLookAndFeel` token；样式在插件内自洽（可后续抽入 `common/ui/`）。
- **i18n**：插件用户可见字符串不强制走 DAW 翻译表（独立交付物）；命名与字符串保持英文，注释用中文（MSVC `/utf-8` 已开）。
- **命名**：目标名/产品名/源码目录名保持一致（目录名去掉空格）：增益类前缀 `Mixo`（MixoGain），效果器类前缀 `Proto`（ProtoEQ / ProtoComp / ProtoL）；`PLUGIN_MANUFACTURER_CODE` 与 `PLUGIN_CODE` 各 4 字符（VST3 规范）；BUNDLE_ID `com.mixotype.plugins.<name小写>`。
- **CMake**：`project()` 声明 `LANGUAGES C CXX`；每个目标 `juce_generate_juce_header()`；MSVC 分支保留 `/utf-8` 与 `/MP`；头文件 `#pragma once` + `JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR`。
- **JUCE 9 API 差异**：写码前 grep 本地 JUCE 头（`../src/ThirdParty/JUCE/`）确认签名——完整清单见 docs/DevelopmentEnvironment.md §5（如无 `prepare()`、`AudioProcessorEditor (AudioProcessor*)` 构造、`createPluginFilter` 签名等）。

## 5. 开发状态

- **MixoKnob**（common/ui/，系列标准旋钮控件，已实现）：微蓝灰半透明圆形旋钮 + 指针（品牌紫 #6C5CE7 压暗、略降饱和变体 #5342D7，旋钮本体为浅灰故压暗保证对比）+ 圆形拖拽（值跟随鼠标绕旋钮中心的角位移，指针在任意半区旋转方向都与鼠标移动一致）+ 拖拽悬浮数值气泡（松手后短暂停留）；半径实例化时可传入（0 = 自适应，超出可用空间时收缩），各实例可用不同半径；基于 `juce::Slider`，数值框/键盘/附件能力保留。规范见 common/AGENTS.md
- **MixoGain**（示例，已实现）：增益旋钮（-20..+20 dB，0 dB 位于 12 点方向，半径 46px）、编辑器背景取调音台面板色 `--bg-panel #1A1A24`（UiDesign.md §2.1 同源）、50ms 平滑斜坡、APVTS 状态存取、VST3 + Standalone 构建验证通过
- **ProtoEQ**（已实现）：10 频段参数均衡器（Pro-Q 风格）——主界面为实时频谱 + 理论频响曲线叠加；双击空白新增频点（最多 10 个）、双击频点复位、单击弹编辑弹窗（静态四旋钮 + 动态 Dyn/THRESH/RANGE/ATTACK/RELEASE + 类型 + Solo/Bypass/删除）、拖动频点改频率/增益（Shift 微调）、Alt+拖拽/滚轮改 Q（shelf/cut 改斜率）、Delete/Backspace 删除、悬停读数气泡；类型 bell/shelf/cut，斜率 6/12/24/48 dB/oct；每频段动态 EQ（dyn/threshold/range/attack/release）与旁通，band solo 隔离监听（bell→带通、shelf/cut→对应侧高/低通），全局输出段（output gain/等功率声像/极性反转）；系数数学在 `ProtoEQ/EqMath.h`（处理器与编辑器共用），bell 用 RBJ peaking、shelf 用标准二阶架式级联、cut 用 Butterworth 高阶，系数逐样本斜坡防爆音；FFT(4096) 频谱分析按平滑峰值归一化，以原子数组发布。详见 ProtoEQ/README.md
- **ProtoComp / ProtoL**：目录预留，未实现（规划见各目录 README.md）

## 6. 相关文档

| 文档 | 关系 |
|------|------|
| [../docs/Agents.md](../docs/Agents.md) | 全局工作手册：红线（§6）、构建（§5）、已知限制（§7.2，含输出端峰值保护——ProtoL 的落点） |
| [../docs/DevelopmentEnvironment.md](../docs/DevelopmentEnvironment.md) | 工具链、JUCE 模块、编译定义、JUCE 9 API 差异清单 |
| [../src/PluginHost/AGENTS.md](../src/PluginHost/AGENTS.md) | DAW 侧插件扫描/实例化——自产 VST3 经此加载 |
| [../src/ThirdParty/JUCE/](../src/ThirdParty/JUCE/) | vendored JUCE（含四处修补），插件工程复用 |
