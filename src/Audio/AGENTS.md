# Audio 模块指南（音频引擎核心）

> 本文件是 `src/Audio/` 模块的工作手册：模块职责、文件结构、关键机制与开发状态，是**本模块代码的权威说明**。改动本模块前必读。
> 全局约定（三类线程总表、全部红线、构建、已知限制）见 [../../docs/Agents.md](../../docs/Agents.md)；UI 侧视觉/控件规格见 [../UI/UiDesign.md](../UI/UiDesign.md)；RPC 接口契约见 [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md)；工程文件格式见 [../App/ProjectFileFormat.md](../App/ProjectFileFormat.md)。

## 1. 模块职责

音频引擎核心：`Engine` 生命周期与传输、`AudioProcessorGraph` 图构建与拓扑更新、片段播放模型（不可变快照）、自动化系统、插件链（推子前/推子后双链，图内包装节点）、延迟回收（graveyard）、离线渲染与实时导出。引擎向 UI 与控制层（RPC）提供同步 API，音频线程只读引擎发布的不可变快照。

**模块边界**：本模块不直接做插件扫描/实例化（见 [../PluginHost/AGENTS.md](../PluginHost/AGENTS.md)）、不写工程文件（见 [../App/AGENTS.md](../App/AGENTS.md)）、不做 UI 绘制。插件实例创建必须发生在消息线程——`PluginFactory::createPlugin` 内部处理线程跳转与超时防御，引擎侧直接调用即可。

核心数据流：RPC/UI 命令 → `CommandDispatcher` → `Engine`（engineLock 串行）；音频设备回调每 block 排空命令队列 → 应用自动化 → `graph.processBlock` → 输出到设备 + 写入监听环形缓冲。**一切图变更经消息线程 `runTopologyUpdate`**。

## 2. 文件结构（每个文件的职责）

```
src/Audio/
├── Engine.h                  # 引擎类定义（全部成员与声明）
├── Engine.cpp                # 生命周期、传输、命令队列、音频回调、离线渲染、延迟回收、自动化应用
├── EngineTrackManagement.cpp # 轨道/发送/插件/片段管理（控制线程 API，改动后触发图重建）
├── EngineGraph.cpp           # 图构建：快照发布、拓扑更新、节点连线、路由环检测
├── Track.h/cpp               # 轨道：参数/颜色/片段/插件链（推子前+推子后）/发送列表（控制线程持有）
├── AutomationSystem.h/cpp    # 自动化曲线存储与插值
├── TrackProcessor.h          # Track 的图包装节点（含播放位置指针，片段混音）
├── TrackBaseNode.h           # 每轨推子节点：volume/pan + 输出电平表（窗口 RMS 计量，推子后插件链在其后取信号）
├── PluginProcessorNode.h     # 插件实例的图包装节点（含旁路标志指针）
└── SendBaseNode.h            # 每发送增益/声像/静音节点（读 SendEntry 原子，平滑增益/声像）
```

新增 `.cpp` 必须加入 `CMakeLists.txt` 的 `target_sources()`（全局约定，见 docs/Agents.md §6）。

## 3. 关键机制

### 3.1 图构建与拓扑更新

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
- **推子节点**（`TrackBaseNode.h`）：`volume`/`pan` 由原子读入 dsp::Gain/Panner，并写 `outputPeakL/R` 电平表（窗口 RMS——`LevelDetector.h` 逐 block 逐声道 RMS + 20ms 单极点平滑，非瞬时峰值）——自动化曲线仍写入轨道原子，经推子节点生效。**音量增益无平滑**（`dsp::Gain` 默认 ramp 时长为 0：每 block 读一次目标、block 内恒定）；自动化按 block 更新目标（§3.5），block 级阶梯在快速音量自动化下可闻（zipper，512/44.1k 下 11.6ms 量级），发送音量经 `SendBaseNode` 同手法。**声像两侧均有平滑**：`dsp::Panner` 内置 50ms 斜坡、单声道轨放置增益 `monoPanGainL/R` 为 20ms 斜坡，快速声像自动化不产生咔嗒。**立体声轨 pan 为 balance 语义**（`dsp::Panner` 默认 `balanced` 规则）：强侧恒 0dB、弱侧线性衰减至 -∞，中心双声道 0dB（无中心凹陷）——对立体声信号不移动能量、只衰减弱侧。**单声道轨的 pan 不走 dsp::Panner**（其两声道携带同一 mono 信号，balance 无效果）：使用等功率放置（`monoPanGainL/R` 平滑 cos/sin 增益，pan=-1 全左、+1 全右、0 双声道等幅 √2/2、每声道 -3dB）——两种法则中心响度差 3dB（balance 中心 0dB vs 等功率中心 -3dB/声道），切换工作模式时中心声像响度随之跳变；**工作模式转换发生在片段渲染**（`Track::renderClips`，见 §3.3）——效果链与发送看到的是已转换的信号，推子节点只做声像放置。

**Master 总线即一条轨道**：`Engine::masterTrackId`（固定 `-1`，`Type::Group` 型轨道，`initialise()` 时创建、`clearAllTracks()` 保留并复位、不可删除、不出现在 `getAllTracks()`/RPC `track.list`）。其链路与普通轨同构：**所有路由到 `-1` 的轨道输出/发送接入 master 的 `TrackProcessor`（图自动求和）→ master 推子前插件 → master `TrackBaseNode`（volume/pan）→ master 推子后插件 → `outputNode`**。master 的 M/S/Pan/推子/插件链全部复用 Track 基础设施（撤销/自动化/序列化免费获得）；master 独奏标志不参与全局 solo 计算（编组轨语义，见 §3.1 独奏传播中 `anySoloActive` 的计算跳过 `masterTrackId`）；master 主电平表由音频回调在输出缓冲上测量（含推子后插件后的最终信号，同为窗口 RMS 检测），非推子节点。

环检测（`wouldCreateRoutingCycle`）沿**输出边 ∪ 发送边** BFS，拒绝成环目标；`setTrackOutput`/`addSendToTrack`/`setSendTargetOnTrack` 共用。删除编组轨道时指向它的输出回退 master、发送被移除。

**通道路由**（`Engine::connectNodes`）：直接映射重叠通道；单声道源复制到双声道目标；立体声源→单声道目标时两通道求和（downmix）。

**关键约束——拓扑更新必须在消息线程**：JUCE 的 `AudioProcessorGraph` 内部有异步更新机制（`handleAsyncUpdate` 在消息线程遍历节点构建渲染序列签名）。从 RPC 线程直接调 `graph.addNode/clear` 会与它并发导致容器损坏、程序崩溃。因此：

- 所有 graph 变更经 `Engine::runTopologyUpdate(op)`：消息线程直接执行；其他线程 `callAsync` + 同步等待（5s 超时防御，等待状态在堆上——超时后消息线程仍能安全执行）。
- **不得在持有 engineLock 时等待**（消息线程的 timer 需要 engineLock，互等会死锁）。
- **`rebuildGraph` 进入时取 `engineLock`**：它遍历 `tracks` 与 `getPluginEntries`，与 RPC 线程持锁的向量修改互斥（`getTrack` 等访问器也取同一把锁，故 rebuildGraph 内部只能直接遍历向量、不得回调 getTrack）；音频线程从不取 engineLock，持锁重建不会卡住音频回调。
- 渲染序列交换（`RenderSequenceExchange`）保证：音频线程在 block 起始换入新序列，旧序列（含节点）由消息线程延迟回收——这是 §3.2 延迟回收模式的基础。
- **轨道+自动化快照发布**：`rebuildGraph` 起始调用 `rebuildTrackSnapshot`（消息线程），把轨道指针数组与**自动化目标快照**（每轨的插件参数指针/发送原子指针及预构建 paramId 字符串）一并原子发布。音频线程在 block 起始换入新快照与新渲染序列，二者保持同步；插件/发送变更（`addPlugin`/`addSend` 等）都会触发 rebuildGraph，快照随之刷新。
- **轨道重排**（`Engine::moveTrack`，轨道头拖拽）：仅改变 `tracks` 向量中用户轨道的顺序（master 固定不动），**unique_ptr 移出再移回、轨道对象全程存活**（音频线程快照仍引用它，无需延迟回收）——图形节点按 trackId 连接、处理顺序由连接拓扑排序决定，向量顺序不影响音频；一次 `rebuildGraph` 发布新顺序，轨道列表/编排视图 lane/混音台条随 30Hz 顺序检测重建，撤销与 `.mxp` 保存以文档顺序记录。

### 3.2 延迟回收（graveyard）模式——本项目最重要的模式

**为什么需要**：graph 的旧渲染序列在音频线程换出后仍被引用，其持有的节点（TrackProcessor/PluginProcessorNode）引用 Track 和插件实例。若控制线程立即销毁这些对象，音频线程可能仍在处理 → 悬垂崩溃。

**机制**：被移除的对象先进入"回收站"（graveyard），仅当**音频线程渲染块数**（`audioBlockCount`）超过移除时的计数 + 2 后，由消息线程的 100ms timer 统一销毁。

**实例**：

1. `Engine::graveyard` — 被删除的轨道（`removeTrack`/`clearAllTracks`）
2. `Engine::retiredTrackArrays` — 旧的轨道指针快照（`rebuildTrackSnapshot`；快照含自动化目标数组 `automationSnapshots`——插件参数指针与发送原子指针，随快照一起延迟销毁）
3. `Track::retiredClipLists` — 旧的 Clip 快照（`swapClipList`）
4. `Track::pluginGraveyard` + `bypassGraveyard` — 被移除的插件实例**及其旁路标志**（包装节点仍引用标志）
5. `Track::sendVolumeGraveyard` + `sendPanGraveyard` + `sendMuteGraveyard` — 被移除发送的音量/声像/静音原子（`SendBaseNode` 与自动化快照仍引用）

**必须遵守**：交换出的旧指针**一律进回收站延迟销毁，绝不立即 delete**——即使它就是控制侧当前副本。音频线程每 block 起始 load 一次指针并持续渲染整个 block；交换后立即删除旧指针会在音频线程处理中途造成 use-after-free 崩溃。即时删除只允许用于**从未发布给音频线程**的初始副本（如 `controlTrackArray` 首次交换前的空数组）。回收站统一由 `flushRetired` 在 block 计数超过阈值后销毁（阈值 = 交换时计数 + 2）。

### 3.3 Clip 模型（不可变快照 + 原子交换）

- `Clip`（路径/起始/长度/内容窗口起点 `sourceOffset`/电平/静音/反向/`shared_ptr<AudioBuffer>`）在控制线程创建并载入音频数据（磁盘 I/O 绝不在音频线程）。片段播放源音频的 `[sourceOffset, sourceOffset + length)` 窗口：`sourceOffset = 0` 为整文件片段；分割后半段与左边缘修剪推进该值，使内容与时间轴粘合（分割/修剪见下）。
- `ClipList` 是不可变快照：控制线程构建新列表 → `audioClips.exchange(newList)` 原子发布 → 旧列表进回收站。
- 音频线程每 block `load` 指针，只读遍历。
- **分割**（`Track::splitClip`）：一次快照交换把片段切成两段——两段拷贝自源 Clip（共享 samples/peaks `shared_ptr`，**音频数据零拷贝**），继承全部属性（增益/静音/反向/淡化形状/路径），仅淡化各自钳制到半段长度；**后半段的 `sourceOffset` 推进 `firstLen`**——内容窗口从切点延续，绝不重放源开头（音频线程 `renderClips` 与编排视图波形绘制共用同一窗口映射）；**增益包络在切点分割**：两半各保留切点同侧的点（后半段时间平移 `-firstLen`），切点处补一个携带包络插值值的边界点，斜坡跨分割无缝延续；分割点须严格位于片段内部（起点/终点上分割返回 -1）。RPC 契约 `clip.split` 返回后半段的新索引（= 原索引 + 1）。**左边缘修剪**（`Track::updateClip`）：右缘锚定、左缘右移时 `sourceOffset` 同步推进，音频保持粘合时间轴；反向手势（左缘左移、右缘仍锚定）把 `sourceOffset` 滚回同样距离——之前被隐藏的内容重新揭示，钳制在源起点（不低于 0），恢复到完整长度后无法继续向左拉伸。移动/右修剪不改变内容窗口。
- **交叉淡化**（`Track::createCrossfade`）：同一轨道两个**重叠**片段——较早者把 `fadeOut` 设为重叠长度、较晚者把 `fadeIn` 设为重叠长度（各钳制到半长）。渲染天然支持重叠（每个 clip 独立混合进轨道缓冲，重叠区两段各自的淡化曲线叠加即交叉淡化）；UI 右键菜单在存在重叠片段时显示 "Create Crossfade"。
- **归一化**（`Track::normalizeClip`）：峰值扫描（`AudioBuffer::getMagnitude`）→ 计算增益 → **复制并缩放**缓冲（源缓冲可能被 duplicate/split/paste 共享，原地修改会污染其他片段）→ 用 `ClipPeaks::fromBuffer` 重建波形峰值缓存。控制线程执行（持 controlLock），骨架片段（无音频）拒绝。
- **淡化曲线形状**（`Clip::fadeCurve`，0=线性 1=对数 2=指数 3=余弦）：`renderClips` 的淡化斜坡按形状计算增益（`t²` / `t(2-t)` / `(1-cos πt)/2`，音频线程零分配 lambda），两段淡化共用同一形状；编排视图淡化阴影斜边同步按曲线绘制。
- **增益包络**（`Clip::gainEnvelope`：按片段内相对时间升序的 `{time, gain}` 点列，0–2 增益；**增益调整开关 `Clip::gainEnvelopeEnabled`**——包络仅在开启时生效，关闭时点列保留但惰性：无增益变化、无绘制曲线、波形复原）：`renderClips` 把片段窗口按包络点切成段，每段用 `addFromWithRamp`（JUCE 9 无 AudioBuffer 重载，传源指针）线性斜坡应用 `level × 包络`；淡化段逐样本叠加包络（保证经过斜坡时包络精确）。包络随快照交换发布，音频线程只读零分配（`clipEnvelopeGainAt` 线性查找，头文件内联共享给 UI 波形缩放）。**开关联动**：开启且无点 → 播种平直 1.0 曲线（音量不变）；设置包络点自动开启；删除最后一个点自动关闭；Clear Envelope 清点并关闭；分割两半继承开关。UI：片段内画 accent 包络折线 + 点（仅开启时），**交互与轨道自动化曲线同构**（见 ../UI/UiDesign.md §8.1）——双击仅在折线附近加点（关闭时双击本体 = 开启并加点）、拖点（时间钳制在邻居点间、不重排、拖拽示数 tip）、右键控制点弹出覆盖式文本框键入 dB 示数（Enter/失焦提交、一次撤销）、Delete/Backspace 删除悬停点、菜单 Gain Adjustment 开关 + Clear Envelope；波形振幅逐列乘包络值（显示随曲线变化，见 ../UI/UiDesign.md §8.1）。
- **时间伸缩**（`Track::stretchClip` → `Utils/TimeStretch`，WSOLA）：离线、一次性的内容处理——Hann 窗 2048、跳步 512、相似性搜索（窗尾 256 样本互相关、±128 搜索、仅第一声道计算其余复用）后重叠相加并按窗权重归一化；结果烘焙进**新缓冲**（源缓冲可能被共享，绝不原地修改）并重建峰值缓存，**片段长度跟随伸缩后音频**。factor 0.25–4；撤销恢复原音频（快照引用源文件）。
- **移调**（`Track::pitchShiftClip` → `Utils/PitchShift`）：时间伸缩 2^(半音/12) 后再用 `LagrangeInterpolator` 重采样回原长度——时长变化互相抵消、只剩音高偏移（±1 八度）。与伸缩同样离线烘焙、撤销可恢复。
- **工作模式转换**（`Track::renderClips`，音频线程、零分配）：片段输出先按**轨道工作模式**（`WorkingMode` 原子）转换再进入效果链/发送——立体声轨：单声道片段复制到双声道（`srcCh = min(ch, 声道数-1)`）；单声道轨：立体声片段 `(L+R)/2` 下混（算术平均——反相源叠合会完全抵消，无相位处理或等功率补偿）后写入双声道（>2 声道片段保留前两声道，图的立体声约束）。转换逐样本发生在片段渲染处，**原始 `shared_ptr<AudioBuffer>` 永不修改**；淡入/淡出为线性斜坡（无等功率/曲线交叉淡化），与片段增益一同作用于转换后的信号。**片段静音**（`Clip::muted`）在渲染入口直接跳过（不产出样本）；**反向播放**（`Clip::reversed`）在源内反向读取：片段偏移 0 对应源末样本、片段尾对应源首样本，淡入淡出仍跟随片段边缘（fade-in 手柄在左上角）。
- UI/工程保存通过 `Track::getClips()`（controlLock 下拷贝）读取——**禁止**直接持有 ClipList 指针跨线程使用。
- **骨架 clip（拖放异步导入）**：`Clip::loading = true` 且 `samples == nullptr` 的 clip 是待加载骨架——拖放时立即入轨（编排视图画色块 + 旋转加载图标，长度按文件头估算），音频线程 `renderClips` 对空 samples 直接跳过。拖入过程中编排视图绘制**半透明骨架预览**（每文件一个、随鼠标移动、与实际落点一致——`ArrangementView::dropTargetLanes` 供预览与 `filesDropped` 共用；文件长度在 `fileDragEnter` 读头估算缓存，paint 不做 I/O；预览宽度裁剪到可视区域——超长文件 × 高缩放下的全宽虚线路径会卡死 UI）。拖放建多轨经 `Engine::addTracks` **批量创建、一次拓扑更新**（逐轨重建在 Debug 构建下会卡顿）；**新建轨道的名称与工作模式取落点文件**（`AudioFileUtils::getChannelCountOf` 读头取声道数：单声道文件 → mono 轨，其余 → 立体声轨；拖到既有轨不改变其模式）。真实导入（拷贝原件到 `Audio/` + SRC 到播放率）在 `ProjectManager` 的**4 个后台 worker**（`ImportLoader` 多实例，非音频线程，共享队列并行处理，单文件内部仍串行）执行，完成经 `MessageManager::callAsync` 回消息线程，用 `Track::setClipData`（`applyToClip`，仅当该 clip 仍为 loading 态时才换入，防撤销/重做/编辑覆盖）填上 samples/path/长度；加载失败则移除骨架。入队由 `ProjectManager::scanAndEnqueueLoadingClips` 完成（编排视图 30Hz timer 调用，按 trackId+clipIndex 去重，撤销/重做恢复的骨架也会被重新入队）。Cache/Peak 缓存写经 `AudioFileUtils` 内文件级锁串行化（并行 worker 处理同一源文件的多个 clip 时不得交错写坏缓存条目）。`loading` 是**瞬态字段**：不参与序列化与撤销快照（保存/恢复后均为 false）。未就绪片段数由 `ProjectManager::getPendingClipCount` 统计，供 `project.getLoadStatus` 查询（AI 等待全部就绪再开始工作）。菜单导入与 `clip.import` RPC 仍走同步 `importClip`。

### 3.4 插件链（包装节点模式，推子前/推子后双链）

- 插件**实例**由 Track 持有（控制线程管理，controlLock）。**双链结构**：`plugins`（推子前，图内位于 `TrackProcessor` 之后、发送抽头/推子之前）+ `postFaderPlugins`（推子后，图内位于 `TrackBaseNode` 之后、输出目标之前）。两条链各自独立的 graveyard（`pluginGraveyard`/`postFaderPluginGraveyard` + 旁路标志回收），操作 API 全部成对镜像（`addPlugin`/`addPostFaderPlugin`、`movePlugin`/`movePostFaderPlugin`、…）。
- **延迟实例化（工程打开）**：VST3 创建必须发生在消息线程，重型插件单次实例化可达数秒——工程打开若同步创建全部插件会把整个打开过程卡住（欢迎页冻结）。因此工程/撤销恢复把插件以**骨架 entry** 放置（`loading=true`、`instance==nullptr`、暂存保存时的参数与状态，瞬态不落盘）：打开立即返回，消息线程的 30Hz 扫描每次实例化一个骨架（`ProjectManager::processNextPendingPlugin` → `createPlugin` → `Track::fillPluginSkeleton` 恢复状态/参数 → `Engine::fillPluginSkeletonOnTrack` 触发一次图重建 → `setPluginReady` 清除 loading）。**loading 标志在图重建发布实例之后才清除**——`project.getLoadStatus` 的 `fullyLoaded` 语义 = 插件已实际入图，不存在"报告就绪但听不到"的窗口。**骨架按 pluginId 定位而非链 index**：加载期间链可被 `movePlugin` 重排，按 index 会把实例填进错误的骨架或永久丢失（clip 无此问题——clip 无链内重排 API）。未就绪骨架不出现在图里（`rebuildGraph` 跳过 `instance==nullptr` 条目，信号直通），UI 显示空名插槽、插件就绪后轮询刷新；`plugin.list` 带 `loading` 字段；骨架期调用 `plugin.*` 参数类方法返回 `-32002 PluginNotFound`（插件未就绪 = 不存在）。骨架放置不触发图重建（图不引用它）；每次就绪一次重建（16 轨工程约 36ms，可接受）。撤销快照与保存把骨架连同暂存参数/状态序列化（`buildProjectTree` 对 `loading` 条目写暂存数据），骨架期保存/撤销不丢插件。单个插件实例化期间 UI 仍短暂无响应（消息线程硬约束，见 docs/Agents.md §7.2 已知限制）。
- 图内放置 `PluginProcessorNode`（包装实例）：`prepareToPlay`/`processBlock` 委托给实例，`getLatencySamples` 上报实例延迟（图自动补偿），`getTailLengthSeconds` 透传。**延迟补偿机制**：包装节点在构造与 `prepareToPlay` 时读取实例的**有效延迟**——旁路调整后包装节点上报给图的值（无旁路参数插件被旁路时为 0，其余为实例 `getLatencySamples()`，JUCE 9 非虚，为插件经 `setLatencySamples` 自报的成员）——并 `setLatencySamples` 上报；图的渲染序列构建时采样各节点延迟，为**短路径注入延迟线**把各并行路径对齐到最长路径（图输出整体晚最长路径延迟，内部对齐）。图仅在拓扑变化或 `prepareToPlay` 时重建序列并重采样延迟——插件在构建**之后**才上报/改变延迟（VST3 `kLatencyChanged` 通知、状态恢复后切换线性相位/前瞻模式、首次 `processBlock` 后才报延迟的插件、无旁路参数插件被旁路/取消旁路）不会被补偿，该轨会明显早于或晚于其他轨。`Engine::checkPluginLatencyChanges`（消息线程 100ms timer，持 engineLock）把实例当前**有效延迟**（与包装节点同一定义）与上次构建的记录（`pluginLatenciesAtLastBuild`，`rebuildGraph` 末尾全量重记）逐条对比，发现变化即触发一次 `rebuildGraph`——重建在 `prepareToPlay` 重读延迟、新序列补上延迟线，补偿 ≤1 个 timer 周期（100ms）内追平；离线渲染期间跳过（不得在渲染线程下换序列）。**防御性扫描**：实测（真实 VST3 实例 + 脉冲测量）spiff/Uni-L/Pro-L 2 的延迟在创建时或 `prepareToPlay` 后即确定、运行中从不变化（spiff 创建即上报 4480，Uni-L `prepareToPlay` 后 2091，Pro-L 2 后 3115），因此仅延迟变化不会触发该扫描——它们的补偿完全来自建图时采样；旁路翻转（有/无旁路参数两类插件）同样经该扫描追平。
  **已知限制**：输出-only 图的总延迟（`Engine::getLatencySamples()` = 图总延迟 + 设备输出延迟）仅经 `system.getInfo` 上报，不用于任何对齐——无输入信号故无需输入补偿；整条混音相对播放头均匀晚最长路径延迟（并行路径已对齐，播放听感一致），自动化参数相对可闻音频有同等微小偏移（<50ms 量级），见 docs/Agents.md §7.2。
- **旁路**：JUCE 9 移除了 `AudioProcessor::setBypassed`；包装节点读取 Track 记录的 `std::atomic<bool>` 旁路标志；标志**堆分配**（`unique_ptr<atomic>`），随实例一起延迟回收（包装节点在旧序列中仍引用它）。**host 旁路与插件内部旁路是同一属性**：标志置位时包装节点调插件 `processBlockBypassed()`（JUCE 9 宿主侧旁路入口——VST3 包装对带 `kIsBypass` 参数的插件置该参数为 1 并让插件在内部旁路下处理，无该参数的插件走基类直通），`Engine::setPluginBypass`/`setPostFaderPluginBypass` 置标志的同时同步置该参数（标志与参数同时翻转，无同步竞态窗口）；反向联动由 `checkPluginLatencyChanges` 扫描完成——把插件的旁路参数值镜像回标志，插件编辑器内点旁路后 insert LED 与图节点跟随更新。**延迟上报跟随旁路**：有旁路参数的插件进入自身内部旁路，其上报延迟（多数插件为 0，前瞻/线性相位设计保持）即信号路径的真实延迟，原样上报；无旁路参数的插件被旁路时是真实直通（`processBlockBypassed` 默认不做处理），有效延迟为 0——旁路翻转经有效延迟变化触发图重建追平补偿。
- 参数访问：RPC/UI 直接读写实例参数（`AudioProcessor::getParameters()` 参数树，非废弃的索引 API）；插件参数内部为原子锁存，宿主标准行为。
- **链内排序**（`Engine::reorderPluginOnTrack`/`reorderPostFaderPluginOnTrack`）：声明式绝对目标位、单次拓扑更新、自动化参数与曲线跟随实例（`automationSwapPluginCurves` 命令）。UI 入口 = 插槽右键上移/下移菜单 + 混音台插槽拖拽重排（见 ../UI/UiDesign.md §5.9）。
- **实例创建/销毁红线**：实例**创建必须发生在消息线程**（JUCE VST3 硬性要求：`VST3PluginInstance::initialise` 含 `JUCE_ASSERT_MESSAGE_THREAD`，VST3 规范规定初始化函数仅可在消息线程调用）。`PluginFactory::createPlugin` 内部处理线程跳转：非消息线程（RPC）调用时 `callAsync` 委托消息线程执行并同步等待（堆上等待状态 + 30s 超时防御，超时返回 nullptr 但任务仍会完成——与 `runTopologyUpdate` 同模式）；消息线程（UI）调用直接执行。**禁止**用后台线程创建插件后让消息线程等待其结果（互等会死锁卡死程序）。实例销毁在控制线程；add/remove 后必须 `runTopologyUpdate` 重建图。

### 3.5 自动化系统

- 每条曲线 `(trackId, paramId) → AutomationCurve`（有序点列，插值：**音量类曲线**（`"volume"`、`"send:<i>:volume"`）在 dB 位置空间插值 `AutomationCurve::interpolateGain`——与编排视图包络线的 dB Y 轴一致，屏幕上的一条直线段即 dB 位置空间线性，播放增益精确落在所画折线上；**其余参数**（pan/mute/插件参数/发送静音/发送声像）线性插值 `AutomationCurve::interpolate`）。paramId 取值：`"volume"`/`"pan"`/`"mute"`（轨道基础参数）、`"plugin:<i>:<p>"`（推子前链第 i 个插件的第 p 个参数）、`"postfader:<i>:<p>"`（推子后链第 i 个插件的第 p 个参数）、`"send:<i>:volume"`/`"send:<i>:pan"`/`"send:<i>:mute"`（第 i 个发送的音量/声像/静音）。
- **写路径**：RPC/UI 的 `automation.setPoint/removePoint/clear` → 入 `AudioCommandQueue` → 音频线程 block 起始 drain → `AutomationSystem::applyCommand`（SpinLock try-lock）修改 map。**音频线程是 map 唯一写者** → 控制线程读（`getCurvePoints` 持 SpinLock 拷贝）与音频线程读（免锁，因写者唯一）均安全。
- **drain 在所有 block 执行（含传输停止时）**：UI 在停止状态下编辑曲线（双击加点/拖点/删点）必须立即可见，若只在播放分支 drain，点不会写入 map（`getCurvePoints` 读不到）。播放分支额外执行 `updateAutomation` 应用曲线。
- **传输停止时图仍处理**（暂停后电平表继续实时反映轨道电平——含持续发声效果器的自生噪声）：`audioDeviceIOCallbackWithContext` 在非渲染状态下每 block 都执行 `graph.processBlock`；**片段渲染**（`Track::renderClips`）经 `TrackProcessor` 的 `(playing || rendering)` 门控在暂停时静音（冻结播放头不得原地重复渲染同一帧产生恒定音）、**设备输出与 AudioMonitor 写入**仅在播放分支（暂停时扬声器静音）、`updateAutomation`/播放头推进仅在播放分支。离线渲染（`rendering=true`，传输停止）自驱图处理，片段照常渲染。
- try-lock 竞争失败 → 命令保留在 `Engine::pendingCommand` 单槽，下个 block 重试。
- **应用**：`Engine::updateAutomation` 在每 block 渲染前把当前播放位置插值到目标参数——轨道原子（volume/pan/mute，`findCurve` 免锁；pan 曲线值 0..1 重映射为 -1..1，0.5=居中，与 ControlAPI 契约一致；**volume 曲线经 `getGainValueAtTime` 在 dB 位置空间插值后直接得到 `setVolume` 的线性 0..2 增益**——曲线值 0.5=0 dB 单位增益、1.0=+6 dB，播放与编辑器所画折线逐点一致，见 `Utils/GainConversions.h`）、插件参数（`AudioProcessorParameter::setValue`，JUCE 保证线程安全）、发送音量/声像/静音原子（**发送音量与轨道音量同语义**：同样 dB 位置空间插值、曲线值 0.5=0 dB → 增益 1.0，写入 0..2 发送增益原子；**发送声像与轨道声像同语义**：曲线值 0..1 重映射为 -1..1、0.5=居中，写入发送声像原子）。插件与发送目标不直接读 Track 的插件/发送向量（控制线程锁保护），而是经**图构建时发布的自动化目标快照**（`TrackArray::automationSnapshots`，见 §3.1/§3.2）：快照预先构建 paramId 字符串并持有参数/原子裸指针，音频线程零分配；快照随 `rebuildGraph` 与轨道数组一起原子发布，其指针生命周期由延迟回收保证。
- **发送音量/声像/静音**：`Track::SendEntry`（targetId + 堆分配 volume/pan/muted 原子，graveyard 延迟销毁），图中 `SendBaseNode` 每 block 读原子经 dsp::Gain + dsp::Panner 应用（音量增益无平滑、声像平滑，与轨道推子同手法，见 §3.1）。
- **推子后插件参数**：与推子前插件同构，paramId 前缀 `"postfader:<i>:<p>"`；快照、曲线清理（`automationRemovePostFaderPluginCurves`/`automationSwapPostFaderPluginCurves` 命令）、`automationParamDisplayName` 均已覆盖。
- **删除闭环（曲线清理）**：删除轨道/插件/发送、移动插件时，相关曲线的数据与启用状态必须跟随链结构变化，否则 map 里残留孤儿曲线（`plugin:<i>:`/`send:<i>:`/`postfader:<i>:` 的索引还会错位）。清理走两条路径，均为**控制线程发起**：
  - 删除编组轨道时，指向它的发送被批量移除（`Track::removeSendsTo`）——每条被删发送同样走下方闭包（`pruneAutomationParams("send", i)` + `automationRemoveSendCurves` 命令，索引从大到小逐个清理，重编号保持有效）；`clearAllTracks`（工程加载）直接调 `AutomationSystem::clearAll()`（持 SpinLock、传输停止，文档化的安全条件）。
  - **曲线数据**（`AutomationSystem` map）：经命令队列派发新命令类型（`automationClearTrack`/`automationRemovePluginCurves`/`automationRemoveSendCurves`/`automationSwapPluginCurves`）由音频线程在 block 起始执行——与常规写入同构，播放中删除也安全；`pruneIndexedCurves` 重建 map（整条曲线 `std::move`，无逐点拷贝）。
  - **启用/选中状态**（`Track::enabledAutomationParams`）：控制线程直接改（`pruneAutomationParams`/`swapAutomationParamIndexes`，controlLock 下）。
  - UI 层"删除曲线"（编排视图右键空白 / 轨道列表下拉框右键 / **自动化参数选择器点灭已启用项**）清除曲线数据（`automationClear` 命令）并 `removeEnabledAutomationParam`（选择器点灭的确认对话框行为见 ../UI/UiDesign.md §8.5）。**删除时参数落位曲线首点**：`automationClear` 在音频线程 erase 前先把曲线第一个点（时间最小编号 0）的值写入参数目标（轨道原子 / 快照插件参数 / 发送原子，`Engine::settleAutomationParam`，与 `updateAutomation` 同一映射）——落位与 erase 在同一 drain pass，本 block 的 `updateAutomation` 已看不到曲线、不会覆盖落位值；空曲线（无点）不落位。RPC `automation.clear` 走同一命令，同样落位。
- **新曲线初始值**：编排视图为空曲线绘制的虚线基线位于参数**当前值**处——`automationParamCurrentValue`（Engine.cpp，与 `automationParamDisplayName` 同层）实时读推子原子/插件参数/发送原子并换算到曲线空间（volume 增益 0..2 → /2、pan -1..1 → (v+1)/2、插件参数直接取归一化值，与 `updateAutomation` 的映射一致）；双击基线上的**首个控制点值即当前值**（曲线初始值取推子/pan/效果器已设值，而非默认 0.5），时间取鼠标位置。基线跟随当前值，推子/旋钮变化后基线随之移动。
- 注意：drain 时 map 插入是**音频线程上稀有的小分配**——这是对"音频线程零分配"规则的一个有界例外（仅当有命令到达时，每命令一次，µs 级），已文档化接受；链结构清理命令同理（每次链编辑一条命令，重建 map 一次）。

### 3.6 离线渲染与实时导出

- `Engine::renderToFile(file, numSamples, progress)`：要求传输停止；置 `rendering` 原子标志（`play()` 拒绝、音频回调跳过处理；**回调同时跳过命令 drain**——渲染线程自己驱动 updateAutomation，并发 drain 会竞争曲线 map）；循环 `updateAutomation + graph.processBlock` 并推进 position（自动化生效）；WAV float32 写出（播放采样率）。`progress` 为可选回调，每 block 从渲染线程调用（0..1，必须廉价——UI 侧经 callAsync 转发），**返回 false 中断渲染**并返回失败结果（部分文件由调用方清理）。
- 时长由 `ProjectManager::calculateProjectLength()` 计算（最后片段结束 + 2s 尾音）。
- `ProjectManager::exportAudio`（导出选项：范围 = 全工程/循环区、位深 = 16/24/32、采样率 = 工程/自定义）：先渲染到同目录临时 WAV（播放采样率 float32），目标率/位深不同时读回经 SRC（与导入同一 Lagrange 插值路径）按目标位深重写（JUCE 16/24-bit 写出自带 dither），成功即替换目标文件。**全工程导出从位置 0 开始渲染；循环区导出从 loopStart 开始**。目标目录自动创建。`progress` 可选回调报告 0..1（渲染段 0..95%、重编码 95..100%），**返回 false 即取消**：中断渲染/重编码，删除临时渲染文件与未完成的目标文件后返回失败。导出选项的工程侧语义与 RPC 契约见 ../App/ProjectFileFormat.md §7 与 ../ControlAPI/ControlApi.md §6.1。
- **UI 导出在工作线程执行**（`MainContent::ExportThread`，消息线程保持响应、模态进度窗口得以动画）：渲染进度经 callAsync 节流（~12 次/秒）更新 `ProgressDialog`，完成/失败回调同样经 callAsync（SafePointer 守卫退出竞态）；`MainContent` 析构 join 导出线程（退出等待导出完成）。**导出进度窗口带取消按钮**（../UI/UiDesign.md §5.13d）：点击置起 `ProgressDialog::isCancelRequested` 原子标志，导出线程每 block 轮询（经 progress 回调返回 false）中断并清理临时文件；完成回调识别为用户取消则不弹错误框。RPC 的 `project.export` 仍同步执行（无进度窗口、不可取消）。
- **实时导出**（`Engine::renderToFileRealTime(file, numSamples, muteOutput, progress)`，主流 DAW "real-time export" 语义）：工程**正常播放**——插件、自动化、计量与现场一致——同时把 master 输出录制成 WAV float32（播放采样率），导出时长 = 实际播放时长。数据路径：音频回调把每 block 的 master 输出交错写入**预分配 SPSC 环形缓冲**（`RealTimeExportCapture`，2s 容量，音频线程零 I/O、零分配；写不下置 overflow 标志），导出线程排空环形缓冲写盘并实时跟上。传输控制：`exportAudio` 预置 position = 渲染起点后 `play()`（可监听，`muteOutput` 时设备输出静音但录音/监听/电平表照常）；**导出期间循环区不 wrap**（导出范围必须线性）；回调在 position 到达导出终点时**裁剪末块**（超出的部分不进文件）并冻结播放头、停止走带。终止路径：`progress` 返回 false 置 `realTimeExportCancel` 原子标志（回调停止走带）→ 排空余量 → 失败返回（部分文件由调用方清理）；环形缓冲 overflow（磁盘跟不上）或 3s 无新数据（走带/设备被停止）同样失败返回，不挂起。capture 对象在结束时经 **blockCount +2 延迟回收**（`retiredRealTimeCapture`，与轨道/插件同一模式）。`renderToFile`/`renderToFileRealTime` 互斥（并发导出返回失败）；实时导出要求设备在运行。RPC `project.export` 的 `realTime`/`mute` 参数走同一路径（同步阻塞调用方线程）。

### 3.7 传输与播放

- **循环播放回绕**：**仅当播放头实际穿越 loopEnd 时回绕到 loopStart**——起点手动定位在 loopEnd 之后不被拉回，起点在 loopStart 之前则播入范围后被捕获。
- **播放到达时间轴末端自动停止**：时间轴末端 = 工程时长 + 1 分钟尾部（音频线程从不可变快照推导）；到达后自动停止，播放头冻结在末端（不越过可见区域）。时间轴显示范围与缩放语义见 ../UI/UiDesign.md §6.5。
- **图自动求和与拓扑排序**：多轨输出/发送汇入同一总线时由 `AudioProcessorGraph` 自动求和；节点处理顺序由连接拓扑排序决定（与 `tracks` 向量顺序无关，见 §3.1 轨道重排）。
- 暂停（传输停止）时图仍处理以保持电平表实时——门控细节见 §3.5。

## 4. 本模块的线程约束与红线

- **音频线程**（设备回调，`Engine::audioDeviceIOCallbackWithContext`）：禁锁、禁分配、禁 I/O；每 block 流程 = drain 命令队列 → （播放时）updateAutomation → graph.processBlock → 电平表计量；播放时输出到设备 + 写 AudioMonitor 环形缓冲。唯一有界例外：命令 drain 中自动化 map 的稀有插入（§3.5）。
- **延迟回收**：被音频线程引用的对象换出后一律进 graveyard 延迟销毁，绝不立即 delete（§3.2）。
- **graph 拓扑变更**一律经 `Engine::runTopologyUpdate`，不得持有 engineLock 等待消息线程（§3.1）。
- **UI 组件**通过 `trackId` + `engine.getTrack()` 访问轨道（禁止持有跨生命周期的 `Track&`）。
- **插件实例**生命周期由 Track（控制线程）管理；包装节点引用实例/旁路标志时，二者必须同步延迟回收（§3.4）。
- **新共享数据**：要么原子交换+延迟回收（不可变快照），要么文档化的锁；音频线程侧必须免锁。
- 完整红线清单与原理见 [../../docs/Agents.md](../../docs/Agents.md) §6（全局权威）。

## 5. 开发状态（已实现）

细节机制见 §3 各小节；未实现项与已知限制见 docs/Agents.md §7.2：

- **音频引擎**：多轨混音、片段播放（淡入淡出/曲线形状/增益/片段静音/反向播放/分割——分割一次快照交换切出两段、共享音频数据零拷贝，后半段内容窗口经 `sourceOffset` 从切点延续（绝不重放源开头）、增益包络在切点分割/交叉淡化——重叠片段早者淡出晚者淡入/归一化——复制缓冲缩放并重建峰值缓存/**增益包络**——片段内点列线性斜坡，音频线程零分配；**增益调整开关**——关闭时包络惰性（点列保留、音量平直）/**离线时间伸缩**（WSOLA，变速不变调，长度跟随伸缩结果）/**离线移调**（伸缩+重采样，变调不变速，长度不变；两者均烘焙新缓冲、撤销可恢复）、**轨道工作模式（单声道/立体声）**（audio 轨可切换：立体声轨复制单声道片段、单声道轨 `(L+R)/2` 下混立体声片段——转换在 `Track::renderClips`，原始音频不改；单声道轨声像为等功率放置；右键创建默认立体声、拖入创建按文件声道数定模式；group/FX/midi 恒立体声；`track.setMode` RPC 可切换）、音量/声像/静音/独奏（独奏沿路由链传播、输出目的地跟随独奏；发送边仅 FX 轨跟随独奏）、自动化曲线（volume/pan/mute、`plugin:`/`postfader:`/`send:`）、循环播放、播放到达时间轴末端自动停止、编组轨道、FX 轨与音频路由（FX 轨不可独奏、跟随发送源独奏；拖效果器至 send 槽空白处自动建 FX 轨并路由；发送含每发送音量/声像/静音）、推子后效果链、master 总线即轨道（`Engine::masterTrackId=-1`，Group 型，不可删除）、离线渲染导出 WAV（可取消——进度窗口取消按钮中断渲染并删除临时文件）、**实时导出**（导出对话框勾选 "Real-time export"：正常播放同时录制 master 输出，可选导出时设备静音；时长 = 实际播放时长）——见 §3.1/§3.3/§3.5/§3.6
- **删除闭环**：轨道/效果器/发送/自动化曲线的删除入口覆盖各处右键菜单与自动化参数选择器；链结构变更自动清理对应自动化曲线数据与启用状态——见 §3.5

## 6. 相关文档

| 文档 | 关系 |
|------|------|
| [../../docs/Agents.md](../../docs/Agents.md) | 全局工作手册：线程模型总表（§4）、全部红线（§6）、已知限制（§7.2） |
| [../App/AGENTS.md](../App/AGENTS.md) | 工程保存/加载/导出编排、插件骨架恢复（`ProjectManager` 侧） |
| [../App/ProjectFileFormat.md](../App/ProjectFileFormat.md) | `.mxp` 格式（片段/自动化/插件元素与引擎状态对应） |
| [../PluginHost/AGENTS.md](../PluginHost/AGENTS.md) | 插件扫描与实例化（`PluginFactory` 线程跳转规则） |
| [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md) | RPC 接口契约（`automation.*`/`clip.*`/`track.*` 的引擎语义） |
| [../UI/UiDesign.md](../UI/UiDesign.md) | UI 视觉/控件规格（波形、包络线、电平表绘制规范） |
| [../Utils/AGENTS.md](../Utils/AGENTS.md) | 命令队列（§3.1）、`AudioFileUtils`/`ClipPeaks`/`TimeStretch`/`PitchShift`/`GainConversions`/`LevelDetector` |
