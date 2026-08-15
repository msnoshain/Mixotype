# Mixotype 工程文件格式规范 v1.2（.mxp）

> 本规范定义 Mixotype DAW 的工程文件（`.mxp`）格式。工程文件为 UTF-8 XML，由 JUCE `ValueTree` 序列化生成；导出音频为 WAV。
> 实现位置：`src/App/ProjectManager.cpp`；相关接口见 [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md) 的 `project.*` 方法。
> 相关文档：工程保存/加载的引擎侧语义、采样率模型与 SRC/Cache 机制见 [AGENTS.md](AGENTS.md) §3（本目录模块指南）；片段/自动化/插件链的引擎机制见 [../Audio/AGENTS.md](../Audio/AGENTS.md)。

---

## 目录

1. [文件结构与工程目录](#1-文件结构与工程目录)
2. [根元素 MixotypeProject](#2-根元素-mixotypeproject)
3. [Transport](#3-transport)
4. [Track](#4-track)
5. [单位与坐标系](#5-单位与坐标系)
6. [保存 / 加载语义](#6-保存--加载语义)
7. [渲染导出（Bounce）](#7-渲染导出bounce)
8. [JSON-RPC 映射](#8-json-rpc-映射)
9. [兼容性策略](#9-兼容性策略)

---

## 1. 文件结构与工程目录

**工程目录模式（v1.1）**：`.mxp` 位于工程目录根，目录内含：

| 条目 | 内容 |
|------|------|
| `Name.mxp` | 工程文件（本规范） |
| `Audio/` | **原始素材副本**（按工程设置 `copyAudioOnImport` 在导入时拷贝；保持源格式与采样率，**从不存重采样音频**） |
| `Cache/` | SRC 重采样缓存（可选加速：`<hash>@<rate>.wav` float32；源文件变更/缓存损坏自动重转） |
| `Peak/` | 波形峰值缓存（可选加速：`<hash>@<rate>.pk`，三级 min/max 金字塔；缺失/损坏时从已载入内存的音频计算并写回） |

新建工程（UI 对话框：名称/位置/采样率/位深/拷贝策略）即创建目录并保存空工程；未保存工程无目录，素材就地引用绝对路径。

```xml
<MixotypeProject version="1.2" name="Untitled" sampleRate="48000" bitDepth="24" copyAudioOnImport="1" duration="26460000" laneHeight="100" timelineZoom="2000">
    <Transport bpm="120" position="4410000"/>
    <Track id="0" name="Vocal" type="audio" mode="stereo" volume="0.85" pan="-0.2"
           muted="0" soloed="0" color="4278255360" sampleRate="48000" height="140">
        <Clip file="Audio/vocal.wav" start="0" length="441000" sourceOffset="0" level="0.9"/>
        <Plugin id="VST3-xxx-..." bypassed="0" chain="pre">
            <Parameter index="0" value="0.5"/>
            <Parameter index="1" value="0.0"/>
            <State>base64...</State>
        </Plugin>
        <Automation paramId="volume">
            <Point time="0" value="0.5"/>
            <Point time="44100" value="1.0"/>
        </Automation>
    </Track>
    <Track id="-1" name="Master" type="group" volume="1.0" pan="0.0"
           muted="0" soloed="0" outputTarget="-1">
        <Plugin id="VST3-limiter-..." bypassed="0" chain="post">
            <Parameter index="0" value="0.8"/>
        </Plugin>
    </Track>
</MixotypeProject>
```

> **Master 总线**：`<Track id="-1" type="group">` 固定序列化为工程内最后一条 Track（引擎 `Engine::masterTrackId`）。它无 Clip/Send（终端输出）；`outputTarget` 属性被保存但加载时忽略。旧版工程文件无此元素 → 加载后 master 保持默认状态（volume 1.0、无插件），向后兼容。

## 2. 根元素 MixotypeProject

| 属性 | 类型 | 必填 | 说明 |
|------|------|------|------|
| version | string | 是 | 格式版本，当前 `"1.2"` |
| name | string | 否 | 工程显示名，默认 `"Mixotype Project"`；可经 RPC `project.rename` 修改、`project.getInfo` 读取，保存/加载闭环 |
| sampleRate | double | 否 | 工程采样率（元数据；新建时设置、加载时自动切换设备，缺省 = 当前设备采样率） |
| bitDepth | int | 否 | 工程位深 16/24/32（导出默认值；缺省 32） |
| copyAudioOnImport | 0/1 | 否 | 导入时是否拷贝原始音频到 `Audio/`（缺省 1） |
| duration | int64 | 否 | **工程时长（采样数）**：时间轴最大显示范围的基准（编排视图横向滚动/缩放到底 = max(本属性, 片段末) + 1 分钟尾部；播放到达该边界自动停止，见 ../UI/UiDesign.md §6.5）。新建工程默认 5 分钟；Preferences > Projects 页编辑当前工程的值（分钟或 M:SS 输入）；保存时恒为 max(本属性, 片段末)（片段被拖到时长之外 → 时长跟随增长）；加载时缺省 0 = 从片段末推导（旧文件向后兼容） |
| laneHeight | double | 否 | **轨道统一基高（像素）**：编排视图/轨道列表 lane 高度的均匀分量（Ctrl+Shift+滚轮缩放、zoom-to-fit 与预设下拉框调整的基高，见 ../UI/UiDesign.md §6.4/§6.5）。保存时由 UI 视图状态写入；加载时恢复，缺省 = 保持当前 UI 值 |
| timelineZoom | double | 否 | **时间轴缩放尺度（采样点/像素）**：编排视图横向缩放的当前值（缩放滑块/滚轮/菜单 Zoom 的 `samplesPerPixel`）。保存时由 UI 视图状态写入；加载时恢复（钳制在缩放范围内），缺省 = 保持当前 UI 值 |

子元素顺序固定：`Transport`、`Track`*。

## 3. Transport

| 属性 | 类型 | 说明 |
|------|------|------|
| bpm | double | 速度，默认 120.0 |
| position | int64 | 保存时的播放位置（采样点），加载后恢复（见 §6）；该属性随撤销快照存在，但撤销/重做不移动播放头（仅工程加载恢复） |
| timeSigNum / timeSigDen | int | 拍号（分子/分母），默认 4/4 |
| loopEnabled | 0/1 | 循环开关 |
| loopStart / loopEnd | int64 | 循环区域（采样点）；end ≤ start 表示无区域 |

## 4. Track

| 属性 | 类型 | 说明 |
|------|------|------|
| id | int | 轨道 ID，加载时按此值重建（全局唯一） |
| name | string | 轨道名 |
| type | enum | `"audio"` / `"midi"` / `"group"` / `"fx"`（master 总线为 `"group"` + `id="-1"`） |
| mode | enum | **工作模式** `"stereo"` / `"mono"`——仅 audio 轨可持久化为 `"mono"`；group/FX/midi 轨恒为 `"stereo"`。缺省 = `"stereo"`（旧工程文件无此属性按立体声加载，向后兼容）。模式决定片段输出进入效果链/发送前的格式转换（立体声轨复制单声道片段；单声道轨把立体声片段 `(L+R)/2` 下混），见 ../ControlAPI/ControlApi.md §6.4 与 ../UI/UiDesign.md §8.1/§8.2 |
| volume | float | 音量 0.0–2.0（>1 为增益补偿，与混音台推子一致） |
| pan | float | 声像 -1.0–1.0 |
| muted / soloed | 0/1 | 静音 / 独奏 |
| color | uint32 | ARGB 主色（`TrackColor::deriveFromBase` 派生其余颜色） |
| sampleRate | double | 保存时工程的采样率（参考值） |
| outputTarget | int | 输出路由目标：编组/FX 轨道 ID，`-1` 表示 master（默认），`-2` 表示 `<None>`（不输出）。仅 group/FX 类型轨道可作为路由目标 |
| automationParams | string | 已启用自动化参数列表，逗号分隔（UI 下拉框状态；曲线数据在 `Automation` 元素中）。缺省为空 |
| automationSelected | string | 当前在编排视图显示的自动化 paramId；缺省/空 = `<None>`（不显示曲线） |
| height | double | **轨道有效高度（像素，36–320）**：编排视图 lane/轨道列表行的实际高度（= 根属性 `laneHeight` 基高 × 单轨系数，border 拖拽调整值，见 ../UI/UiDesign.md §6.4）。由 UI 视图状态写入；加载时恢复为基高的比例系数。缺省 = 基高（无单轨调整）。master 轨道（`id="-1"`）无 lane，不写此属性 |

### 4.1 Clip（音频片段）

| 属性 | 类型 | 说明 |
|------|------|------|
| file | string | **存储路径**：工程目录内 → 相对路径（如 `Audio/vocal.wav`，相对 `.mxp` 所在目录）；工程目录外（未拷贝的外部引用）→ 绝对路径 |
| start | int64 | 时间轴起始位置（采样点） |
| length | int64 | 片段长度（采样点） |
| sourceOffset | int64 | **内容窗口起点**（源音频内第一个播放的采样点）：整文件片段为 0（缺省）；分割后半段与左边缘修剪的片段非 0——播放与波形绘制都从该偏移取源音频，时间轴位置无关（v1.1 及更早文件无此属性 → 0） |
| level | float | 片段增益 0.0–2.0（>1 为增益补偿） |
| fadeIn / fadeOut | int | 线性淡入/淡出长度（采样点），默认 0 |
| muted | 0/1 | 片段静音（独立于轨道静音），默认 0 |
| reversed | 0/1 | 反向播放源音频（波形镜像显示），默认 0 |
| fadeCurve | int | 淡化曲线形状：0=线性（默认）1=对数 2=指数 3=余弦；作用于片段两个淡化 |
| envelopeEnabled | 0/1 | **增益调整开关**，默认 0：`1` = 增益包络生效（音量/波形/显示曲线随包络变化）；`0` = 包络惰性（即使有 `EnvelopePoint` 子元素也不生效，曲线隐藏、波形复原）。**旧文件（无此属性）向后兼容**：存在包络点则按开启加载 |

子元素：

- `EnvelopePoint`：`time`（**片段内相对**采样位置 0..length）、`gain`（0–2，默认 1.0）——增益包络点，按 `time` 升序存储；无包络时无子元素。点列仅在 `envelopeEnabled=1` 时生效（关闭时保留但惰性）

约定：片段可放在时间轴任意位置；`start + length` 允许超过源文件长度（超出部分播放为静音）；片段内容窗口为源音频 `[sourceOffset, sourceOffset + length)`——分割后半段与左边缘修剪用非 0 的 `sourceOffset` 保持音频与时间轴粘合（见 ../Audio/AGENTS.md §3.3）；片段音频由**后台导入线程**读入内存（打开工程时先放骨架 clip，音频逐条就绪，见 §6）——**采样率与工程不一致时先 SRC 到播放采样率**（4 点 Lagrange，缓存于 `Cache/`，见 §6）。**编组/FX 轨道（type="group"/"fx"）不含 Clip 元素**——其音频仅由路由/发送到它的其他轨道提供。

### 4.2 Plugin（效果器）

| 属性 | 类型 | 说明 |
|------|------|------|
| id | string | 扫描器标识（`PluginDescription::createIdentifierString()`），用于重新实例化 |
| bypassed | 0/1 | 旁路状态 |
| chain | enum | 所属链：`"pre"`（推子前，缺省——旧文件无此属性按 pre 加载，向后兼容）或 `"post"`（推子后，图内位于推子 `TrackBaseNode` 之后） |

子元素：

- `Parameter`：`index`（参数序号）、`value`（归一化 0.0–1.0）
- `State`：插件 `getStateInformation()` 的 Base64 编码；为空表示无状态

约定：插件按 `Parameter`/`State` 顺序在链上排列；缺失的插件文件加载时跳过并记警告。推子前链元素在前、推子后链（`chain="post"`）元素在后。

### 4.3 Send（发送）

| 属性 | 类型 | 说明 |
|------|------|------|
| target | int | 发送目标：`-1` 表示 master，或 group/FX 轨道 ID |
| volume | double | 发送增益（0–2，默认 1.0） |
| pan | double | 发送声像（-1–1，默认 0.0） |
| muted | int | 发送静音（0/1，默认 0） |

发送语义（取信号位置在效果器链之后、推子之前；目标约束）见 [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md) §6.4。每条发送携带独立增益/声像/静音（随工程持久化与撤销快照）。加载时在**全部轨道创建之后**恢复（两遍加载）；旧版工程文件无后三属性 → 加载后使用默认值（增益 1.0、声像居中、未静音），向后兼容。

### 4.4 Automation（自动化曲线）

| 属性 | 类型 | 说明 |
|------|------|------|
| paramId | string | 参数标识：`"volume"`/`"pan"`/`"mute"`（轨道基础参数）、`"plugin:<i>:<p>"`（推子前链第 i 个插件的第 p 个参数）、`"postfader:<i>:<p>"`（推子后链第 i 个插件的第 p 个参数）、`"send:<i>:volume"`/`"send:<i>:pan"`/`"send:<i>:mute"`（第 i 个发送的音量/声像/静音） |

子元素 `Point`：`time`（采样点）、`value`（归一化 0.0–1.0），按 time 升序。

曲线的**显示状态**（是否启用、下拉框选中项）由 Track 的 `automationParams`/`automationSelected` 属性持久化；曲线数据本身在此元素中。

## 5. 单位与坐标系

- 时间：**采样点**（int64），与 `Engine::getPosition()` 一致；播放时以**播放（设备）采样率**换算——clip 音频在导入/加载时已 SRC 到该采样率。
- 工程采样率（根属性 `sampleRate`）是**元数据**：新建时设置、加载时尝试自动切换设备；两者不一致时播放速度仍正确（SRC 以实际设备率为目标），仅导出默认采样率以工程设置为准。
- 自动化值：归一化 0.0–1.0（音量、声像、插件参数统一）。
- BPM：每分钟节拍数。

## 6. 保存 / 加载语义

- **保存**：从引擎状态实时读取（轨道参数、片段、插件实例状态、自动化曲线），不要求传输停止。clip `file` 保存为存储路径（§4.1）。**视图状态**（根属性 `laneHeight`/`timelineZoom` + 各轨 `height`，见 §2/§4）由 UI 经 `ProjectManager::viewStateBuilder` 回调写入——**不在撤销快照内**（快照 `buildProjectTree` 只含引擎状态：撤销/重做不移动播放头、不改变缩放与轨道高度）。无 UI 注册回调时（无界面环境）视图状态不写入。
- **加载**：**必须先停止传输**（`transport.stop`）。加载流程：
  1. 读取工程元数据（`sampleRate`/`bitDepth`/`copyAudioOnImport`）
  2. 尝试把设备采样率切换到工程采样率（失败仅记日志，不中止）
  3. 停止并清空全部轨道（延迟回收保证音频线程安全）
  4. 清空自动化曲线
  5. 按 `id` 重建轨道（保持原 ID）
  6. 重建插件链：按 `id` 从扫描列表实例化 → 恢复参数 → 恢复状态 → 旁路
  7. 恢复片段为**骨架 clip**（`Clip::loading`，长度取存档值 `length`——裁剪/超源片段保持原长度）——音频**不在此步骤加载**：后台导入线程随后逐个读取（存储路径相对 → 工程目录根解析）→ **经 `Cache/` 加载**（命中直接读；否则 SRC 到播放采样率并写缓存；源文件与缓存均缺失时移除该片段并记警告）→ 同步**读取 `Peak/` 波形峰值缓存**（命中直接读；否则从已载入缓冲计算并写回，供编排视图绘制波形）。**加载不做素材拷贝**——clip 引用的文件（`Audio/` 副本或外部绝对路径）原样引用加载，SRC/峰值缓存以其自身为 key 生成一次后复用；拷贝仅发生在**导入**时（见下段）。消息线程不被音频 I/O 阻塞，打开后片段逐个就绪（加载图标 → 波形出现）。**撤销/重做恢复（`restoreStateXml`）不走该路径**：恢复前把引擎内存中仍存活的片段音频（samples/peaks）与插件实例收集为池（`RestorePool`，片段按解析后路径匹配、插件按轨道/链/插件 id 匹配），恢复时直接复用——片段带音频就绪、插件由既有实例填充（快照参数/状态应用到实例上，无需 VST3 重建），未命中的（快照新增的片段/插件）才退回骨架与延迟实例化；未匹配的插件实例经引擎 graveyard 延迟回收。工程加载（`load()`）不建池——不同工程目录下相对路径解析不一致，且插件状态以新文件为准。
  8. 恢复自动化曲线（直接写入，因传输已停止）
  9. 恢复 Transport `position`（播放位置）——仅在工程加载路径执行（撤销/重做不移动播放头）
  10. 视图状态（缩放尺度/轨道高度）经 `viewStateApplier` 回调交给 UI 应用（RPC 加载路径下延迟到消息线程；加载的文件已不是当前工程时跳过）
- 加载失败（文件损坏/插件缺失）：跳过缺失项并返回警告，不中止整个加载。
- **导入**（UI 拖放/菜单、`clip.import`）：先按 `copyAudioOnImport` 决定是否拷贝**原始文件**到 `Audio/`（重名自动避让；已保存工程才拷贝，未保存就地引用），再 SRC 到播放采样率（缓存读写语义同 §6 加载）。**拖放导入的片段在创建骨架时就预留拷贝目标名**（`reserveImportPath`：需要拷贝 → 返回 `Audio/` 下的避让相对路径；否则返回源路径）——骨架的 `file` 属性直接写最终形态，加载期间任何时刻保存，`.mxp` 记录的都是最终路径；后台加载按预留名拷贝，磁盘文件与持久化路径始终一致。拷贝条件不满足时（拷贝策略关闭/工程未保存）记日志说明跳过原因。

## 7. 渲染导出（Bounce）

`project.export` 将当前工程离线渲染为 WAV：

| 选项 | 说明 |
|------|------|
| 范围 | `"project"`（全工程 = `max(clip.start+length)` + 2s 尾部）/ `"loop"`（循环区 `loopStart..loopEnd`，要求已设置循环） |
| 位深 | 16/24/32（默认 = 工程位深；16/24-bit 写出自带 dither） |
| 采样率 | 默认 = 工程采样率；自定义时渲染后重采样 |

渲染期间传输自动应用，完成后位置停在渲染终点；要求传输处于停止状态（见 ../ControlAPI/ControlApi.md §4.7）。UI 默认输出路径见 ../UI/UiDesign.md §8.5。

## 8. JSON-RPC 映射

全部 RPC 方法的参数与返回见 [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md) §6（`track.*`/`project.*`/`transport.*`）；本规范 §4 各元素与 RPC 方法的对应关系已在各节注明，不再重复列表。

## 9. 兼容性策略

- `version` 属性用于未来格式演进；未知属性/元素被忽略（ValueTree 天然容忍）。
- **旧版（v1.0）文件兼容**：无 `sampleRate`/`bitDepth`/`copyAudioOnImport` 属性的文件 → 缺省为当前设备采样率 / 32 / 拷贝开启；clip `file` 为绝对路径 → 原样加载（相对路径解析仅对相对值生效）。
- **v1.1 文件兼容**：clip 无 `sourceOffset` 属性 → 缺省 0（整文件内容窗口）。
- 采样率不写入轨道级处理数据；clip 音频始终以播放采样率为准（SRC 目标）。
