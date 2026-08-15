# Mixotype Control API — 接口设计与使用手册

> 本文档是 Control API 的**唯一权威文档**：既定义了接口的**设计蓝图**（为什么这样设计、完整的接口面规划、尚未实现的方法契约、设计决策），也是**已实现接口的完整参考**（连接方式、协议、错误码、全部方法参数与调用示例）。开发人员（AI agent 或脚本作者）应能仅凭本文档完成连接、操作参数、处理错误的全部工作。
>
> 标记约定（贯穿全文）：**✅ 已实现**（可直接调用）；**➕ 设计定案、待实现**（调用返回 `-32601` Method not found）；**△ 未来预留**（仅设计意图）。
>
> 实现位置：`src/ControlAPI/JsonRpcServer.cpp`（传输层）、`src/ControlAPI/CommandDispatcher.cpp`（注册表分发）、`src/ControlAPI/methods/`（各域方法实现）。底层机制见 [AGENTS.md](AGENTS.md)（本模块指南）与 [../Audio/AGENTS.md](../Audio/AGENTS.md)；工程文件格式见 [../App/ProjectFileFormat.md](../App/ProjectFileFormat.md)。

---

## 目录

1. [概述](#1-概述)
2. [设计原则](#2-设计原则)
3. [接口面总览](#3-接口面总览)
4. [连接与协议](#4-连接与协议)
5. [错误码体系](#5-错误码体系)
6. [方法参考](#6-方法参考)
7. [典型调用示例](#7-典型调用示例)
8. [事件推送（预留）](#8-事件推送预留)
9. [实现架构](#9-实现架构)
10. [设计决策记录](#10-设计决策记录)

---

## 1. 概述

Mixotype 面向 AI 自动混音：AI agent 通过实时控制接口像专业混音师一样操作 DAW，并实时监听混音结果。Control API 就是这条通道——**JSON-RPC 2.0 over TCP**，覆盖全部功能域（轨道管理、插件参数、自动化曲线、工程文件、传输控制、音频监听），让 AI 拥有完整的"感知—行动闭环"。

接口设计遵循一个根本立场：**AI 是产品的一等公民**。接口面不是"实现了什么就暴露什么"的被动结果，而是从"AI 混音师完整工作流"倒推的完整清单，先定契约再实现——新增能力必须先在设计层面定案（本文档），再进入代码。

接口以**方法注册表**架构实现（§9）：每个方法一个 `RpcMethod` 对象、参数契约显式声明（`ParamSchema`）、领域错误码可编程处理——文档与实现由同一契约约束，不会脱节。

---

## 2. 设计原则

接口面由 **AI 混音师完整工作流**倒推，覆盖 8 个能力域：

```
① 感知工程   枚举轨道/片段/插件/发送 → 查询参数
② 调整结构   建删轨道、路由、发送、导入/移动/裁剪/淡化片段
③ 处理声音   插件链增删/排序/旁路/参数读写
④ 平衡自动化 音量/声像/静音/独奏 + 全曲线自动化
⑤ 试听评估   传输控制、实时电平、音频监听、离线导出
⑥ 修改回溯   Undo/Redo（与 UI 共享撤销栈）
⑦ 持久化     新建/保存/加载
⑧ 环境       插件列表、音频设备、延迟、版本
```

四条约束规则约束所有接口增改，任何新方法必须满足：

| 规则 | 说明 |
|------|------|
| **读写对称** | 任何 `set` 必有对应 `get`——AI 必须能读回当前状态（如 `setBPM`/`getBPM` 成对） |
| **枚举优先** | 每个实体域先能 `list`，才能谈操作。AI 的第一步永远是枚举：不知道有哪些轨道/插件/片段，就无法操作它们 |
| **聚合读取** | 状态类接口一次返回完整对象（如 `transport.getInfo` 一次给出播放状态/位置/速度/拍号/循环区/工程长度），减少 AI 的往返延迟 |
| **契约显式** | 每个方法的参数表（名称/类型/必填/默认值）即规范本身。实现按契约校验参数，文档从契约生成——两者不可能脱节 |

---

## 3. 接口面总览

共 **9 个方法域**（`<域>.<动词>[<宾语>]` 命名）：

| 域 | 职责 | 对应能力域 |
|----|------|-----------|
| `project.*` | 工程生命周期：新建/保存/加载/导出 | ⑦ |
| `history.*` | 撤销/重做（与 UI 的 Ctrl+Z/Y 共享同一撤销栈） | ⑥ |
| `transport.*` | 传输控制：播放/位置/速度/循环区/拍号 | ⑤ |
| `track.*` | 轨道生命周期、参数、路由、发送、插件链挂载 | ①②④ |
| `clip.*` | 片段（独立于轨道的时间轴对象） | ② |
| `plugin.*` | 插件参数、旁路、链内排序 | ③ |
| `automation.*` | 自动化曲线 | ④ |
| `audio.*` | 主输出监听与电平 | ⑤ |
| `system.*` | 环境：插件列表、音频设备、延迟 | ⑧ |

**全方法速查**（✅ 已实现 **92 个**；△ 预留 2 个）：

| 域 | 方法 |
|----|------|
| `project.*` | ✅ new / save / load / export / getInfo / rename / getLoadStatus |
| `history.*` | ✅ undo / redo / canUndo / canRedo |
| `transport.*` | ✅ play / stop / pause / setPosition / getPosition / setBPM / getBPM / setLoopRegion / setLoopEnabled / getLoopInfo / setTimeSignature / getTimeSignature / getInfo |
| `track.*` | ✅ create / delete / getInfo / rename / setVolume / setPan / setMute / setSolo / setMode / setColor / getColors / setOutput / getLevels / list / addSend / removeSend / setSendTarget / getSends（含 volume/muted）/ setSendVolume / setSendPan / setSendMute / addPlugin / removePlugin |
| `clip.*` | ✅ list / import / remove / move / resize / setLevel / setFades / setMuted / setReversed / setFadeCurve / normalize / crossfade / setEnvelopePoint / removeEnvelopePoint / clearEnvelope / setEnvelopeEnabled / stretch / pitchShift / split |
| `plugin.*` | ✅ getParameters / setParameter / bypass / unbypass / list / setIndex |
| `automation.*` | ✅ setPoint / getCurve / removePoint / clear / getParams / clearTrack |
| `audio.*` | ✅ startMonitor / stopMonitor / getBufferStats / getMonitorInfo / getLevels　△ readBuffer |
| `system.*` | ✅ getPluginList / rescanPlugins / getLatencyInfo / getAudioDevices / setAudioDevice / setSampleRate / setBufferSize / getInfo / listMethods |

---

## 4. 连接与协议

### 4.1 连接

- **协议**：TCP，端口 **9832**，监听 `127.0.0.1`。
- 连接后保持**长连接**；每个客户端一个独立线程，所有命令由服务端 `commandLock` 串行化——多客户端同时调用不会并发修改引擎，客户端无需自行加锁。
- 退出/断开直接关闭 socket 即可。

```python
import socket, json
s = socket.create_connection(("127.0.0.1", 9832))
```

### 4.2 请求格式

每行一个 JSON-RPC 2.0 请求对象，**以换行符 `\n` 分隔**：

```json
{"jsonrpc":"2.0","id":1,"method":"track.getInfo","params":{"trackId":0}}
```

| 字段 | 类型 | 说明 |
|------|------|------|
| `jsonrpc` | string | 固定 `"2.0"` |
| `id` | number / string / null | 客户端自选，**原样回显**到响应；建议递增整数 |
| `method` | string | 方法名，见 §6 |
| `params` | object | 参数，**可省略**（省略等价于 `{}`）；显式传入非对象值（如 `params: 5`）报 `-32602` |

### 4.3 响应格式

**成功**：

```json
{"jsonrpc":"2.0","id":1,"result":0}
```

**失败**：

```json
{"jsonrpc":"2.0","id":1,"error":{"code":-32001,"message":"Track not found"}}
```

**⚠ 多行响应**：响应用 `JSON::toString` 序列化，**对象/数组类型的 `result` 会跨多行输出**（一行一个字段），仅以 `\n` 结尾。客户端必须**按括号平衡读取**完整 JSON，不能按行解析；`result` 为标量（数字/布尔）时是单行。读取器示例：

```python
def call(s, method, params=None, next_id=[0]):
    next_id[0] += 1
    req = {"jsonrpc": "2.0", "id": next_id[0], "method": method}
    if params is not None:
        req["params"] = params
    s.sendall((json.dumps(req) + "\n").encode("utf-8"))
    buf = b""
    while True:                      # 累计读取直到 JSON 完整（括号平衡）
        buf += s.makefile("rb").readline()
        try:
            return json.loads(buf.decode("utf-8"))
        except json.JSONDecodeError:
            continue
```

### 4.4 参数契约

每个方法声明自己的参数契约（§6 各表）：**必填参数缺失**、**类型不符**（如把 `volume` 传成字符串）返回 `-32602`，消息指明具体参数名。可选参数缺失时使用默认值。

| 类型 | 接受的值 |
|------|---------|
| `int` / `int64` | JSON 整数；也接受整数值的浮点（`1.0`） |
| `double` | JSON 任意数字 |
| `bool` | `true` / `false` |
| `string` | JSON 字符串 |

### 4.5 单位与数值约定

| 量 | 约定 |
|----|------|
| **时间** | 采样点（int64）。播放位置、loop 区域、片段 `start`/`length`、自动化 `time` 均以采样点为基准；与秒/小节换算需用工程采样率（`system.getLatencyInfo` 返回当前设备采样率） |
| **volume**（轨道/片段/发送） | 0.0–2.0（>1 为增益补偿，与混音台推子一致） |
| **pan** | -1.0–1.0（-1 全左，1 全右） |
| **自动化值** | 归一化 0.0–1.0，直接写入对应参数 |
| **color** | ARGB uint32，如 `0xFF4FC3F7`（`0xFF` 开头为不透明） |

### 4.6 异步语义（fire-and-confirm）

`automation.*` 的更改类操作经 **lock-free 命令队列**入队，**立即返回 `true`**，实际由音频线程在下个 block 起始应用（传输停止时也会立即排空，停止状态下的曲线编辑立即可见）。读操作（`getCurve`）同步返回。队列满时返回 `-32015 CommandQueueFull`。

### 4.7 重操作前置条件

`project.new` / `project.load` / `project.export` 要求传输处于**停止状态**（引擎侧硬性约束；预留错误码 `-32010 TransportNotStopped`，当前由 `-32603` 携带消息）。

---

## 5. 错误码体系

### 5.1 标准码（JSON-RPC 2.0 规范，语义已收敛）

**标准码只承担规范语义**（每个码语义唯一，不承载资源类错误），资源类错误一律走领域码（§5.2）——客户端可编程区分处理：

| 码 | 名称 | 唯一语义 |
|----|------|---------|
| `-32700` | ParseError | 请求行不是合法 JSON（`id` 为 `null`） |
| `-32600` | InvalidRequest | 请求不是对象 / 缺 `method` |
| `-32601` | MethodNotFound | 方法名未注册（含已设计未实现的方法） |
| `-32602` | InvalidParams | **仅**参数契约错误：缺必填、类型不符、`params` 非对象 |
| `-32603` | InternalError | 仅内部故障：工程操作失败、插件附加失败、设备切换失败等 |

### 5.2 领域码（-32000 系）

`-32000` 至 `-32099` 是 JSON-RPC 2.0 规范保留给"实现定义的服务器错误"的区间，用于承载领域错误，客户端可编程处理（区分重试、跳轨、告警）。

**资源不存在**：

| 码 | 名称 | 触发场景 |
|----|------|---------|
| `-32001` | TrackNotFound | `trackId` 不存在 |
| `-32002` | PluginNotFound | `pluginIndex` 越界 |
| `-32003` | ClipNotFound | `clipIndex` 越界 |
| `-32004` | SendNotFound | `sendIndex` 越界 |
| `-32005` | ParamNotFound | 插件参数 `paramIndex` 越界 |
| `-32006` | AutomationParamNotFound | `paramId` 不是该轨可自动化参数（随 `automation.getParams` 一并实现） |

**目标/操作不合法**：

| 码 | 名称 | 触发场景 |
|----|------|---------|
| `-32007` | InvalidSendTarget | 发送目标非法（非 group/FX、与输出目标相同、成环） |
| `-32008` | InvalidOutputTarget | 输出目标非法（预留语义，当前非法目标被静默拒绝保持原路由） |
| `-32009` | TrackCannotHoldClips | 向不承载片段的轨道类型（编组/FX）导入片段 |
| `-32010` | TransportNotStopped | 重操作要求传输停止（预留语义，当前由 -32603 携带消息） |
| `-32016` | InvalidMode | 工作模式不合法：非 audio 轨设置模式（group/FX/midi 恒立体声）或模式字符串非 `"mono"`/`"stereo"` |

**外部资源失败**：

| 码 | 名称 | 触发场景 |
|----|------|---------|
| `-32011` | AudioFileLoadFailed | 音频文件加载失败 |
| `-32012` | PluginLoadFailed | 插件实例化失败 |
| `-32013` | DeviceNotFound | 设备名在可用设备列表中不存在 |
| `-32014` | DeviceNotAvailable | 音频设备管理器不可用（应用启动早期） |
| `-32015` | CommandQueueFull | 命令队列满（异步操作被丢弃） |

> 注：`-32006`/`-32008`/`-32010` 三个码已设计定案但当前实现尚未触发（`-32010` 对应 `project.new/load/export` 在传输未停止时的语义，当前由 `-32603` 携带消息；`-32006`/`-32008` 待对应校验落地），列在此处保证错误码全局唯一、客户端可预先处理。

### 5.3 错误响应信封

错误响应可携带 `data` 字段补充定位信息（当前实现未使用，客户端可选读取）：

```json
{"jsonrpc":"2.0","id":7,"error":{"code":-32001,"message":"Track not found","data":{"trackId":42}}}
```

---

## 6. 方法参考

> 参数表：**粗体**为必填；可选参数注明默认值。示例中的 `←` 为响应。

### 6.1 `project.*` — 工程生命周期

新建、保存、加载、离线导出。保存不要求传输停止；加载/导出要求停止。工程文件为 XML 格式，见 [../App/ProjectFileFormat.md](../App/ProjectFileFormat.md)。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `project.new` | `sampleRate?` double（默认 = 当前设备采样率；提供时自动尝试切换设备采样率，失败返回 `-32603` 携带提示）、`bitDepth?` int 16/24/32（默认 32，工程元数据，导出默认位深） | `true` | ✅ |
| `project.save` | **`path`** string（`.mxp` 文件） | `true` | ✅ |
| `project.load` | **`path`** string | `true`（要求停止；缺失插件/文件跳过并记日志；加载时自动尝试切换设备采样率到工程采样率） | ✅ |
| `project.export` | **`path`** string, `duration?` int64（默认 = 工程长度 + 2s 尾音）, `range?` string `"project"`/`"loop"`（默认 `"project"`；`"loop"` 要求已启用循环区）, `bitDepth?` int 16/24/32（默认 = 工程位深）, `sampleRate?` double（默认 = 工程采样率；与工程不同时导出后重采样）, `realTime?` bool（默认 false；true = 实时导出——播放走带同时录制 master 输出，时长 = 实际播放时长，**同步调用将阻塞该客户端线程数分钟**）, `mute?` bool（默认 false；仅实时导出有效——录制时设备静音） | `true`（要求停止；离线渲染时自动化生效） | ✅ |
| `project.getInfo` | — | `{name, path, length, sampleRate, bitDepth, trackCount, dirty}`（`name` 为工程显示名，可经 `project.rename` 修改；`path` 未保存过为空串；`length` 为 `max(clip.start+length)` + 2s 尾音；`sampleRate`/`bitDepth` 为工程元数据，新建时设置、加载时恢复） | ✅ |
| `project.rename` | **`name`** string | `true`（随 `project.save` 持久化到 `.mxp` 根元素，加载时恢复） | ✅ |
| `project.getLoadStatus` | — | `{fullyLoaded, pendingClips, pendingPlugins}`（`pendingClips` = 音频尚未后台加载完成的片段数；`pendingPlugins` = 尚未实例化的插件数（打开时骨架恢复，消息线程逐个实例化，见 ../Audio/AGENTS.md §3.4）；`fullyLoaded` = 两者均为 0；无工程打开时 `{fullyLoaded:true, pendingClips:0, pendingPlugins:0}`） | ✅ `project.load` 返回时界面即可操作，片段音频在后台并行加载、插件延迟实例化；AI 工作流轮询此方法，待 `fullyLoaded` 后再开始混音 |

```json
→ {"jsonrpc":"2.0","id":1,"method":"project.save","params":{"path":"C:\\projects\\mix1\\mix1.mxp"}}
← {"jsonrpc":"2.0","id":1,"result":true}

→ {"jsonrpc":"2.0","id":2,"method":"project.export","params":{"path":"C:\\projects\\mix1.wav","range":"loop","bitDepth":24,"sampleRate":48000}}
← {"jsonrpc":"2.0","id":2,"result":true}

→ {"jsonrpc":"2.0","id":3,"method":"project.getLoadStatus","params":{}}
← {"jsonrpc":"2.0","id":3,"result":{"fullyLoaded":false,"pendingClips":5,"pendingPlugins":2}}
```

### 6.2 `history.*` — 撤销/重做

与 UI 的 Ctrl+Z/Y **共享同一撤销栈**（基于整工程快照，60 步）——AI 与人类可互相撤销对方的操作，这是"人机同台"产品承诺的一部分。栈空时 `undo`/`redo` 幂等返回 `true`，配合 `canUndo`/`canRedo` 查询状态。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `history.undo` | — | `true`（栈空时幂等；播放中调用会先自动停止传输） | ✅ |
| `history.redo` | — | `true`（同上） | ✅ |
| `history.canUndo` | — | `bool` | ✅ |
| `history.canRedo` | — | `bool` | ✅ |

> **RPC 修改与撤销栈**：全部同步修改类方法（track/clip/plugin 编辑、发送音量静音、BPM/拍号/循环区设置）在调用时自动进入共享撤销栈——AI 的每个修改都可被 UI 或 AI 撤销，反之亦然。异步方法（`automation.*` 更改类）与导航/工程/设备类操作不进栈。

### 6.3 `transport.*` — 传输控制

播放/停止/暂停、位置、速度、循环区、拍号。参数均为引擎原子，读写即时生效。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `transport.play` / `stop` / `pause` | — | `true` | ✅ |
| `transport.setPosition` | **`position`** int64 | `true` | ✅ |
| `transport.getPosition` | — | int64 | ✅ |
| `transport.setBPM` | `bpm?` double 默认 120.0 | `true` | ✅ |
| `transport.getBPM` | — | double | ✅ |
| `transport.setLoopRegion` | **`start`** int64, **`end`** int64（end≤start 禁用回绕） | `true` | ✅ |
| `transport.setLoopEnabled` | `enabled?` bool 默认 true | `true` | ✅ |
| `transport.getLoopInfo` | — | `{enabled, start, end}` | ✅ |
| `transport.setTimeSignature` | `num?` int 默认 4, `den?` int 默认 4 | `true` | ✅ |
| `transport.getTimeSignature` | — | `{num, den}` | ✅ |
| `transport.getInfo` | — | `{playing, position, bpm, timeSig:{num,den}, loop:{enabled,start,end}, projectLength}` | ✅ 聚合读取，一次调用取代多次往返 |

```json
→ {"jsonrpc":"2.0","id":1,"method":"transport.setBPM","params":{"bpm":128}}
← {"jsonrpc":"2.0","id":1,"result":true}

→ {"jsonrpc":"2.0","id":2,"method":"transport.setLoopRegion","params":{"start":0,"end":882000}}
← {"jsonrpc":"2.0","id":2,"result":true}
```

### 6.4 `track.*` — 轨道

轨道生命周期、参数（音量/声像/静音/独奏/颜色）、路由（输出目标、发送）、插件链挂载（插件参数与排序见 `plugin.*`）。**片段操作已迁至 `clip.*`**（§6.5）。

**路由语义**：`track.setOutput` 的目标必须是 **group/FX 类型轨道**的 ID、`-1`（master，默认）或 `-2`（`<None>`，信号不向任何地方输出）。路由到普通轨道/自身/不存在的轨道/会形成环路的目标被**静默拒绝**（路由保持不变，仍返回 `true`）。删除编组轨道时，所有路由到它的轨道自动回退 master、指向它的发送被移除。

**发送语义**：`track.addSend` 将轨道信号在**效果器链之后、推子之前**复制一份路由到目标（`-1` 或 group/FX 轨道 ID）；目标**不能与该轨道的输出目的地相同**（否则同一信号两份进入同一总线）；无效目标返回 `-32007`。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `track.create` | `type?` string: `"audio"`（默认）/`"midi"`/`"group"`/`"fx"` | 新轨道 ID | ✅ |
| `track.delete` | **`trackId`** | `true` | ✅ |
| `track.getInfo` | **`trackId`** | `{id, type, mode, volume, pan, muted, soloed, color, numPlugins, outputTarget, numSends}` | ✅ |
| `track.rename` | **`trackId`**, **`name`** string | `true` | ✅ |
| `track.setMode` | **`trackId`**, **`mode`** string: `"mono"`/`"stereo"` | `true`（仅 audio 轨；非 audio 轨返回 `-32016`，见下注） | ✅ |
| `track.setVolume` | **`trackId`**, `volume?` double 默认 1.0 | `true` | ✅ |
| `track.setPan` | **`trackId`**, `pan?` double 默认 0.0 | `true` | ✅ |
| `track.setMute` | **`trackId`**, `muted?` bool 默认 false | `true` | ✅ |
| `track.setSolo` | **`trackId`**, `solo?` bool 默认 false | `true` | ✅ |
| `track.setColor` | **`trackId`**, `color?` uint32 默认 `0xFF4FC3F7` | `true` | ✅ |
| `track.getColors` | **`trackId`** | `{base, waveform, waveformLine, trackBackground, trackHeader, faderAccent, muted}`（各为 ARGB uint32） | ✅ |
| `track.setOutput` | **`trackId`**, `outputTargetId?` int 默认 -1 | `true`（非法目标静默拒绝） | ✅ |
| `track.getLevels` | **`trackId`** | `{outputPeak}` float（窗口 RMS 电平，见 UiDesign.md §8.2） | ✅ |
| `track.list` | — | `[{id, name, type, mode}]` | ✅ 枚举优先——AI 第一步总是先列出工程中的轨道（**不含 master 总线**；master 经 `trackId:-1` 显式寻址，见下注） |
| `track.addSend` | **`trackId`**, **`targetId`** int | 新发送索引 | ✅ |
| `track.removeSend` | **`trackId`**, **`sendIndex`** | `true` | ✅ |
| `track.setSendTarget` | **`trackId`**, **`sendIndex`**, **`targetId`** | `true` | ✅ |
| `track.getSends` | **`trackId`** | `[{index, target, volume, pan, muted}]` | ✅ |
| `track.setSendVolume` | **`trackId`**, **`sendIndex`**, `volume?` double 默认 1.0 | `true`（0–2，与自动化 `send:<i>:volume` 写同一原子） | ✅ |
| `track.setSendPan` | **`trackId`**, **`sendIndex`**, `pan?` double 默认 0.0 | `true`（-1–1，与自动化 `send:<i>:pan` 写同一原子） | ✅ |
| `track.setSendMute` | **`trackId`**, **`sendIndex`**, `muted?` bool 默认 false | `true` | ✅ |
| `track.addPlugin` | **`trackId`**, **`pluginPath`** string（用 `system.getPluginList` 返回的 `path`）, `chain?` | 插件在链上的索引 | ✅ |
| `track.removePlugin` | **`trackId`**, **`pluginIndex`**, `chain?` | `true` | ✅ |

> **master 总线注**：master 是引擎内固定轨道（`id = -1`，Group 型，名称 "Master"）。`track.list` 不返回它，但全部 `track.*`/`plugin.*` 方法可用 `trackId:-1` 直接寻址（读音量/峰值、设 M/S/Pan、挂载双链插件等）；`track.delete` 拒绝删除它。master 独奏标志不参与全局独奏逻辑（编组轨语义）。

> **FX 轨道注**：FX 轨（`type="fx"`）是纯效果总线——不承载片段（`clip.import` 返回 `-32009`）、不可手动独奏（`track.setSolo` 对 FX 轨静默忽略、`soloed` 恒为 `false`）：其输入全部来自其他轨道的发送，独奏它会静音其来源而失去信号。发送语义与路由语义同样适用于 FX 轨（发送/输出目标可以是 FX 轨，FX 轨也可作为发送源）。A 独奏时，A 发送到的 FX 轨 B 跟随独奏（保持可听），见 ../Audio/AGENTS.md §3.1。

> **工作模式注**：`track.setMode` 把轨道的**工作模式**切为 `"mono"`/`"stereo"`——只对 audio 轨有效（group/FX/midi 是恒立体声的总线，`mode` 恒为 `"stereo"`，调用返回 `-32016`）；未知模式字符串同样返回 `-32016`。模式决定片段输出如何进入效果链与发送（立体声轨把单声道片段复制到双声道；单声道轨把立体声片段 `(L+R)/2` 下混后复制到双声道——原始音频永不修改），也决定电平表显示（立体声轨左右分条、单声道轨单条，见 UiDesign.md §8.2）；**片段波形显示与模式无关**——只看片段自身声道数（立体声片段恒上下分声道，见 UiDesign.md §8.1）。右键菜单/拖放创建的轨道默认立体声；拖入音频新建的轨道跟随文件的声道数（单声道文件 → mono 轨）。

```json
→ {"jsonrpc":"2.0","id":1,"method":"track.create","params":{}}
← {"jsonrpc":"2.0","id":1,"result":0}

→ {"jsonrpc":"2.0","id":2,"method":"track.create","params":{"type":"group"}}
← {"jsonrpc":"2.0","id":2,"result":1}

→ {"jsonrpc":"2.0","id":3,"method":"track.setOutput","params":{"trackId":0,"outputTargetId":1}}
← {"jsonrpc":"2.0","id":3,"result":true}

→ {"jsonrpc":"2.0","id":4,"method":"track.setVolume","params":{"trackId":0,"volume":0.85}}
← {"jsonrpc":"2.0","id":4,"result":true}

→ {"jsonrpc":"2.0","id":5,"method":"track.getInfo","params":{"trackId":0}}
← {"jsonrpc":"2.0","id":5,"result":{"id":0,"type":"audio","mode":"stereo","volume":0.85,"pan":0.0,"muted":false,"soloed":false,"color":4283417591,"numPlugins":0,"outputTarget":1,"numSends":0}}
```

### 6.5 `clip.*` — 片段

**域定位**：片段是时间轴上**独立于轨道的对象**；当前实现模型中片段由宿主轨道持有（不可变快照 + 原子交换，见 ../Audio/AGENTS.md §3.3），因此所有方法以 `trackId + clipIndex` 定位——与 `automation.*` 的 `trackId + paramId` 同构。未来片段提升为独立对象（跨轨引用/共享片段）时方法签名不变。

音频数据在导入时读入内存（控制线程）：源文件先按需**拷贝原始音频**到工程 `Audio/` 目录（若工程已保存为工程目录模式且文件不在目录内），再 **SRC 到工程采样率**（源采样率与工程不一致时；重采样缓存见 ../App/AGENTS.md §3.5，缓存命中时免转换），片段时间轴坐标以工程采样率为准。片段可放在时间轴任意位置，`start + length` 允许超过源文件长度（超出部分播放为静音）。**编组轨道不能持有片段**（`clip.import` 返回 `-32009`）。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `clip.list` | **`trackId`** | `[{index, filePath, start, length, level, fadeIn, fadeOut, muted, reversed, fadeCurve, envelope, envelopeEnabled}]`（`filePath` 为**工程内相对路径**（工程目录模式）或绝对路径（外部引用），与 `.mxp` 中保存一致；`envelope` = 增益包络点数组 `[{time, gain}]`，按时间升序，空数组 = 无包络；`envelopeEnabled` = 增益调整开关（`true` = 包络生效）） | ✅ |
| `clip.import` | **`trackId`**, **`filePath`** string, `startTime?` int64 默认 0, `level?` double 默认 1.0 | 新片段索引 | ✅ |
| `clip.remove` | **`trackId`**, **`clipIndex`** | `true` | ✅ |
| `clip.move` | **`trackId`**, **`clipIndex`**, **`startTime`** int64 | `true`（仅移动起点，长度不变） | ✅ |
| `clip.resize` | **`trackId`**, **`clipIndex`**, **`startTime`** int64, **`length`** int64 | `true` | ✅ |
| `clip.setLevel` | **`trackId`**, **`clipIndex`**, `level?` double 默认 1.0 | `true`（片段增益 0–2） | ✅ |
| `clip.setFades` | **`trackId`**, **`clipIndex`**, `fadeIn?` int64 默认 0, `fadeOut?` int64 默认 0 | `true`（线性淡化，采样点） | ✅ |
| `clip.setMuted` | **`trackId`**, **`clipIndex`**, `muted?` bool 默认 true | `true`（片段静音，独立于轨道静音） | ✅ |
| `clip.setReversed` | **`trackId`**, **`clipIndex`**, `reversed?` bool 默认 true | `true`（反向播放源音频） | ✅ |
| `clip.setFadeCurve` | **`trackId`**, **`clipIndex`**, `curve?` int 默认 0 | `true`（淡化曲线形状：0=线性 1=对数 2=指数 3=余弦，作用于片段两个淡化；越界值钳制为线性） | ✅ |
| `clip.normalize` | **`trackId`**, **`clipIndex`**, `targetDb?` double 默认 -1.0 | `true`（把片段峰值缩放到 `targetDb` dBFS——复制并缩放音频缓冲（源缓冲可能被其他片段共享，绝不原地修改），重建波形峰值缓存；骨架片段（音频未加载）返回 `-32003`） | ✅ |
| `clip.crossfade` | **`trackId`**, **`clipIndexA`**, **`clipIndexB`** | `true`（两片段须在同一轨道且**重叠**：较早者淡出、较晚者淡入，各钳制到片段半长；不重叠返回 `-32003`） | ✅ |
| `clip.setEnvelopePoint` | **`trackId`**, **`clipIndex`**, **`time`** int64, `gain?` double 默认 1.0 | `true`（增益包络点：`time` 为**片段内相对**采样位置（0..length），按时间插入并保持升序，同时间点覆盖；增益 0–2 钳制；**设置点自动开启增益调整**（包络生效）；越界返回 `-32003`） | ✅ |
| `clip.removeEnvelopePoint` | **`trackId`**, **`clipIndex`**, **`time`** int64 | `true`（按相对时间删除包络点；**删除最后一个点后增益调整自动关闭**；该时间无点返回 `-32003`） | ✅ |
| `clip.clearEnvelope` | **`trackId`**, **`clipIndex`** | `true`（清空增益包络点并关闭增益调整） | ✅ |
| `clip.setEnvelopeEnabled` | **`trackId`**, **`clipIndex`**, `enabled?` bool 默认 true | `true`（增益调整开关：开启时片段内自动化曲线生效（无可视点则播种一条平直 1.0 曲线）；关闭时曲线隐藏、波形复原、音量不再随曲线变化——**已有包络点保留**，重新开启即恢复） | ✅ |
| `clip.stretch` | **`trackId`**, **`clipIndex`**, `factor?` double 默认 1.0 | `true`（**离线时间伸缩**（WSOLA，变速不变调）：结果烘焙进新缓冲，**片段长度跟随伸缩后音频**；factor 0.25–4，越界/骨架片段返回 `-32003`；撤销恢复原音频） | ✅ |
| `clip.pitchShift` | **`trackId`**, **`clipIndex`**, `semitones?` double 默认 0.0 | `true`（**离线移调**（时间伸缩 + 重采样，变调不变速）：结果烘焙进新缓冲，长度不变；semitones -12..12（±1 八度），越界/骨架片段返回 `-32003`；撤销恢复原音频） | ✅ |
| `clip.split` | **`trackId`**, **`clipIndex`**, **`splitTime`** int64 | `{newClipIndex}`（`splitTime` 为时间轴采样位置，须严格位于片段内部；两段共享同一音频数据，新片段（后半段）索引 = 原索引 + 1） | ✅ |

```json
→ {"jsonrpc":"2.0","id":1,"method":"clip.import","params":{"trackId":0,"filePath":"C:\\audio\\vocal.wav","startTime":44100,"level":0.9}}
← {"jsonrpc":"2.0","id":1,"result":0}

→ {"jsonrpc":"2.0","id":2,"method":"clip.move","params":{"trackId":0,"clipIndex":0,"startTime":88200}}
← {"jsonrpc":"2.0","id":2,"result":true}

→ {"jsonrpc":"2.0","id":3,"method":"clip.list","params":{"trackId":0}}
← {"jsonrpc":"2.0","id":3,"result":[{"index":0,"filePath":"C:\\audio\\vocal.wav","start":88200,"length":441000,"level":0.9,"fadeIn":0,"fadeOut":0,"muted":false,"reversed":false}]}
```

### 6.6 `plugin.*` — 插件

参数读写、旁路与链内排序。**`trackId` 为必填**（契约显式，§2）。插件定位键为 `pluginIndex`（**链内**序号，自 0 起）；兼容键名 `pluginId`（与 `pluginIndex` 二选一，同语义）。

**双链（推子前/推子后）**：每条轨道有两条插件链——推子前链（图内位于推子 `TrackBaseNode` 之前，`chain:"pre"`，默认）与推子后链（图内位于推子之后，`chain:"post"`）。除 `plugin.list` 外全部方法接受可选 `chain` 参数（`"pre"`/`"post"`，缺省 `"pre"`），`pluginIndex` 在所选链内寻址。**master 总线是 id `-1` 的轨道**（Group 型，见 §6.4 注），`plugin.list` 传 `trackId:-1` 可枚举 master 的双链插件。

**旁路联动**：`plugin.bypass`/`plugin.unbypass` 置 host 旁路标志的同时置插件自身的旁路参数（VST3 `kIsBypass`，与插件编辑器内的旁路按钮是**同一属性**）——`plugin.list` 的 `bypassed` 字段始终反映联动后的实际状态（插件编辑器内切换旁路后 ≤100ms 镜像回标志，见 ../Audio/AGENTS.md §3.4）。旁路翻转经有效延迟变化触发图重建，延迟补偿 ≤100ms 内追平，被旁路轨不会相对其他轨提前或滞后。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `plugin.getParameters` | **`trackId`**, **`pluginIndex`**, `chain?` | `[{index, name, value, defaultValue}]`（value 为归一化 0–1） | ✅ |
| `plugin.setParameter` | **`trackId`**, **`pluginIndex`**, **`paramIndex`**, **`value`** double 0–1, `chain?` | `true` | ✅ |
| `plugin.bypass` | **`trackId`**, **`pluginIndex`**, `bypass?` bool 默认 true, `chain?` | `true` | ✅ |
| `plugin.unbypass` | **`trackId`**, **`pluginIndex`**, `chain?` | `true` | ✅（等价 `plugin.bypass {bypass:false}`，保留兼容） |
| `plugin.list` | **`trackId`** | `[{index, chain, name, id, manufacturer, bypassed, loading, numInputChannels, numOutputChannels}]`——**两条链合并返回**（先全部 `"pre"` 再全部 `"post"`）；`index` 为链内序号；manufacturer/channels 来自扫描描述，文件缺失时为空/0；`loading` = 工程打开后尚未实例化的骨架（`name` 为空，就绪后变为 false，见 ../Audio/AGENTS.md §3.4） | ✅ 枚举——`plugin.setIndex` 的前置：AI 必须先知道链上插件与各自 (chain, index) |
| `plugin.setIndex` | **`trackId`**, **`pluginIndex`**, **`newIndex`**, `chain?` | `true` | ✅ 声明式目标位置：插件移动到链内 `newIndex`（越界返回 -32000 系错误），一次拓扑更新、自动化参数与曲线跟随实例 |

```json
→ {"jsonrpc":"2.0","id":1,"method":"plugin.getParameters","params":{"trackId":0,"pluginIndex":0}}
← {"jsonrpc":"2.0","id":1,"result":[{"index":0,"name":"Threshold","value":0.5,"defaultValue":0.5},{"index":1,"name":"Ratio","value":0.3,"defaultValue":1.0}]}

→ {"jsonrpc":"2.0","id":2,"method":"plugin.setParameter","params":{"trackId":0,"pluginIndex":0,"paramIndex":1,"value":0.6}}
← {"jsonrpc":"2.0","id":2,"result":true}

→ {"jsonrpc":"2.0","id":3,"method":"plugin.list","params":{"trackId":-1}}
← {"jsonrpc":"2.0","id":3,"result":[{"index":0,"chain":"pre","name":"EQ","id":"VST3-...","bypassed":false,...},{"index":0,"chain":"post","name":"Limiter","id":"VST3-...","bypassed":false,...}]}
```

### 6.7 `automation.*` — 自动化曲线

曲线以 `(trackId, paramId)` 为键。**paramId 取值**：

| paramId | 语义 |
|---------|------|
| `"volume"` | 轨道音量（0–1 线性增益缩放：0 = 静音、0.5 = 0 dB 单位增益、1.0 = +6 dB；**点间按 dB 感知插值**——与编排视图 dB Y 轴一致，播放增益精确落在所画折线上） |
| `"pan"` | 轨道声像（0–1 映射到 pan -1..1，0.5 = 居中；点间线性插值） |
| `"mute"` | 轨道静音（≥0.5 视为静音） |
| `"plugin:<i>:<p>"` | 推子前链第 `i` 个插件的第 `p` 个参数（`plugin.getParameters` 的索引；点间线性插值） |
| `"postfader:<i>:<p>"` | 推子后链第 `i` 个插件的第 `p` 个参数（点间线性插值） |
| `"send:<i>:volume"` / `"send:<i>:pan"` / `"send:<i>:mute"` | 第 `i` 个发送的音量/声像/静音（volume 值语义与轨道 `"volume"` 相同：0.5 = 0 dB、dB 感知插值；pan 值语义与轨道 `"pan"` 相同：0.5 = 居中、线性插值；mute ≥0.5 视为静音） |

**静音语义**（DAW 标准行为）：存在非空曲线时，每 block 由自动化值覆盖对应参数——UI 手动操作与 RPC 设置均被曲线覆盖。

**异步语义**见 §4.6：更改类操作经命令队列立即确认，音频线程下个 block 应用。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `automation.setPoint` | **`trackId`**, **`paramId`**, **`time`** double 采样点, **`value`** double 0–1 | `true`（异步） | ✅ |
| `automation.getCurve` | **`trackId`**, **`paramId`** | `[{time, value}]`（time 升序） | ✅ |
| `automation.removePoint` | **`trackId`**, **`paramId`**, **`pointIndex`** | `true`（异步） | ✅ |
| `automation.clear` | **`trackId`**, **`paramId`** | `true`（异步；**非空曲线清除后参数落于曲线首点值**，空曲线无影响） | ✅ |
| `automation.getParams` | **`trackId`** | `[{paramId, name}]`：基础（volume/pan/mute）+ 每插件每参数 + 每发送 volume/pan/mute；`name` 为人类可读名（如 `"Send 1 (Master) Volume"`） | ✅ 枚举优先——AI 写曲线前先列出该轨全部可自动化参数 |
| `automation.clearTrack` | **`trackId`** | `true`（异步，清空该轨全部曲线） | ✅ |

```json
→ {"jsonrpc":"2.0","id":1,"method":"automation.setPoint","params":{"trackId":0,"paramId":"volume","time":0,"value":0.5}}
← {"jsonrpc":"2.0","id":1,"result":true}

→ {"jsonrpc":"2.0","id":2,"method":"automation.getCurve","params":{"trackId":0,"paramId":"volume"}}
← {
   "jsonrpc":"2.0",
   "id":2,
   "result":[
      {"time":0,"value":0.5},
      {"time":44100,"value":1.0}
   ]
}
```

### 6.8 `audio.*` — 主输出监听与电平

将主输出写入 lock-free 环形缓冲（容量 1 秒，交错 float32 PCM），供 AI 进程实时读取——"感知—行动闭环"的感知侧。当前版本数据为**进程内**缓冲，RPC 只能查看统计信息；跨进程共享内存读取（`audio.readBuffer`）为 △ 预留。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `audio.startMonitor` | `channels?` int 默认 2, `sampleRate?` int 默认 44100 | `true` | ✅ |
| `audio.stopMonitor` | — | `true` | ✅ |
| `audio.getBufferStats` | — | `{availableToRead, availableToWrite, overflowCount}` | ✅ |
| `audio.getMonitorInfo` | — | `{channels, sampleRate, capacity}`（capacity 为每通道采样数，1 秒） | ✅ |
| `audio.getLevels` | — | `{outputPeak}` float（master 输出的窗口 RMS 电平，同 `track.getLevels` 语义） | ✅ |
| `audio.readBuffer` | `numSamples?`, `offset?` | 交错 float32 PCM 数组 | △（共享内存实现后） |

```json
→ {"jsonrpc":"2.0","id":1,"method":"audio.startMonitor","params":{"channels":2,"sampleRate":48000}}
← {"jsonrpc":"2.0","id":1,"result":true}

→ {"jsonrpc":"2.0","id":2,"method":"audio.getBufferStats","params":{}}
← {"jsonrpc":"2.0","id":2,"result":{"availableToRead":0,"availableToWrite":0,"overflowCount":0}}
```

### 6.9 `system.*` — 环境

插件列表、音频设备管理、延迟信息。设备类方法要求音频设备管理器就绪（应用启动早期返回 `-32014`）。

| 方法 | 参数 | 返回 | 状态 |
|------|------|------|------|
| `system.getPluginList` | — | `[{id, name, manufacturer, category, format, numInputChannels, numOutputChannels, path}]`（`path` 用于 `track.addPlugin`；`id` 为工程文件中的插件标识） | ✅ |
| `system.rescanPlugins` | — | `true`（触发后台子进程扫描，立即返回；完成后自动加载新缓存） | ✅ |
| `system.getLatencyInfo` | — | `{latencySamples, sampleRate, bufferSize, outputLatencySamples, inputLatencySamples}` | ✅ |
| `system.getAudioDevices` | — | `{devices:[{type,name}], currentDevice, sampleRate, bufferSize}` | ✅ |
| `system.setAudioDevice` | `deviceName?` string, `sampleRate?` double, `bufferSize?` int | `true`（未传的项保持当前值） | ✅ |
| `system.setSampleRate` | `sampleRate?` double | `true` | ✅ |
| `system.setBufferSize` | `bufferSize?` int | `true` | ✅ |
| `system.getInfo` | — | `{name, version, port}` | ✅ |
| `system.listMethods` | — | `[方法名]`（注册表全量，已实现集合） | ✅ 注册表白送——客户端可自省协议能力 |

```json
→ {"jsonrpc":"2.0","id":1,"method":"system.getLatencyInfo","params":{}}
← {"jsonrpc":"2.0","id":1,"result":{"latencySamples":480,"sampleRate":48000.0,"bufferSize":480,"outputLatencySamples":480,"inputLatencySamples":480}}

→ {"jsonrpc":"2.0","id":2,"method":"system.setBufferSize","params":{"bufferSize":256}}
← {"jsonrpc":"2.0","id":2,"result":true}
```

---

## 7. 典型调用示例

一个完整的 AI 混音会话（Python）：连接 → 建轨 → 导入音频 → 编组路由 → 加插件并调参 → 写自动化 → 播放试听 → 导出。**注意**：以下请求为逐行发送、按括号平衡读取（响应读取器见 §4.3）。

```python
import socket, json

def call(s, method, params=None, next_id=[0]):
    next_id[0] += 1
    req = {"jsonrpc": "2.0", "id": next_id[0], "method": method}
    if params is not None:
        req["params"] = params
    s.sendall((json.dumps(req) + "\n").encode("utf-8"))
    buf = b""
    while True:
        buf += s.makefile("rb").readline()
        try:
            return json.loads(buf.decode("utf-8"))
        except json.JSONDecodeError:
            continue

s = socket.create_connection(("127.0.0.1", 9832))

# 1. 建两条音频轨 + 一条编组轨，歌声轨路由到编组
vocal = call(s, "track.create", {})["result"]                # 0
drums = call(s, "track.create", {})["result"]                # 1
group = call(s, "track.create", {"type": "group"})["result"] # 2
call(s, "track.setOutput", {"trackId": vocal, "outputTargetId": group})
call(s, "track.setOutput", {"trackId": drums, "outputTargetId": group})
call(s, "track.rename", {"trackId": vocal, "name": "Vocal"})

# 2. 导入音频（绝对路径；采样点单位）
call(s, "clip.import", {"trackId": vocal, "filePath": r"C:\audio\vocal.wav", "startTime": 0, "level": 0.9})
call(s, "clip.import", {"trackId": drums, "filePath": r"C:\audio\drums.wav", "startTime": 0})

# 3. 歌声轨加压缩器并调参（路径来自 system.getPluginList）
call(s, "track.addPlugin", {"trackId": vocal, "pluginPath": r"C:\VST3\compressor.vst3"})
call(s, "plugin.getParameters", {"trackId": vocal, "pluginIndex": 0})
call(s, "plugin.setParameter", {"trackId": vocal, "pluginIndex": 0, "paramIndex": 1, "value": 0.6})

# 4. 写音量自动化（异步生效，下个 block 应用）
call(s, "automation.setPoint", {"trackId": vocal, "paramId": "volume", "time": 0, "value": 0.8})
call(s, "automation.setPoint", {"trackId": vocal, "paramId": "volume", "time": 44100, "value": 1.0})

# 5. 播放试听，然后停止
call(s, "transport.play")
# ... 试听期间可随时读位置、查询曲线 ...
call(s, "transport.stop")

# 6. 导出 WAV（离线渲染，自动化生效；要求停止状态）
call(s, "project.export", {"path": r"C:\projects\mix1.wav"})
```

**错误处理范式**：对每个响应检查 `error` 字段；`-32602` 表示请求本身有问题（查本文档参数表），`-32001`~`-32006` 表示资源不存在（如轨道被 UI 删除，重新枚举后再操作），`-32015` 表示命令队列满（稍后重试）。

---

## 8. 事件推送（预留）

当前协议为纯请求-响应：AI 无法感知**人类或其他 agent 的改动**。预留服务端主动推送（JSON-RPC **notification**，无 `id`），配套 `system.subscribe` / `system.unsubscribe` 订阅模型：

| 事件 | 载荷 | 触发时机 |
|------|------|---------|
| `mixotype.trackAdded` / `trackRemoved` | `{trackId}` | 轨道增删（UI 与 RPC 双源） |
| `mixotype.trackChanged` | `{trackId, params:[…]}` | 轨道参数/路由/插件链变化 |
| `mixotype.transportChanged` | `{playing, position}` | 播放状态/位置变化 |
| `mixotype.pluginScanFinished` | `{count}` | 后台扫描完成 |
| `mixotype.projectChanged` | `{name, dirty}` | 工程加载/改名/保存 |

本期不实现；事件名与接口形态在此定案，保证未来协议兼容。

---

## 9. 实现架构

> 本节面向**扩展接口的开发人员**：如何新增一个 RPC 方法，以及线程模型的红线。

### 9.1 目录结构

`src/ControlAPI/` 的完整目录树（各文件职责注释）见 [AGENTS.md](AGENTS.md) §2。要点：方法实现按域分组于 `src/ControlAPI/methods/`（每文件一组注册函数，域见 §3）。

### 9.2 分发流程

`dispatch()` 全程持 `commandLock` 串行化所有命令（多客户端不并发改引擎；UI 线程不取该锁）。固定流程——解析请求 → 注册表查找 → `validateParams` 按 `ParamSchema` 契约校验 → 执行 → `RpcError` 统一转错误信封（各步错误码见 §5，机制见 [AGENTS.md](AGENTS.md) §3.1）。

方法实现**不接触请求 id、不构建信封**——只返回 result 或抛 `RpcError(code, message)`。

### 9.3 新增一个方法（三步）

1. **在本文档定案契约**（§6 方法表：名称、参数、返回、错误码）。
2. 在对应域的 `methods/<Domain>Methods.cpp` 写一个 `RpcMethod` 子类：

```cpp
class GetBpmMethod final : public RpcMethod
{
    juce::var execute(ExecutionContext& ctx, const Params& p) override
    {
        return ctx.engine.getBPM();   // 抛 RpcError 表示失败
    }
    const std::vector<ParamSchema>& schema() const override
    {
        static const std::vector<ParamSchema> s;   // 无参数；有参数时声明名称/类型/必填
        return s;
    }
};
```

3. 在 `registerTransportMethods()`（同文件末尾）加一行 `registry.add<GetBpmMethod>("transport.getBPM");`，并把 `.cpp` 加入 `CMakeLists.txt` 的 `target_sources`。

分发主逻辑、参数校验、错误信封均不触碰；`system.listMethods`（实现后）自动包含新方法。

### 9.4 线程模型红线

- `dispatch` 在 **RPC 客户端线程**执行，持 `commandLock` 全程串行。
- 方法内禁止**直接改 graph 拓扑**（轨道/插件增删）——引擎 API（`addTrack`/`removePluginFromTrack` 等）内部经 `runTopologyUpdate` 跳转消息线程执行，方法实现直接调用引擎公开 API 即可。
- 插件实例化（`track.addPlugin`）必须发生在消息线程——`PluginFactory::createPlugin` 内部处理线程跳转与超时防御，方法实现直接调用。
- 自动化写入走 lock-free 命令队列（`Engine::enqueueCommand`），音频线程在下个 block 应用——方法实现无需关心。
- 资源查找统一用 `ExecutionContext` 助手（`requireTrack` 等），错误码全局一致，禁止手写 `if (track == nullptr) return makeError(...)` 式锅炉板。

---

## 10. 设计决策记录

接口演进中的关键决策与理由（新增方法时保持连贯）：

| # | 决策 | 结论 | 理由 |
|---|------|------|------|
| D1 | 撤销/重做域归属 | **独立 `history.*`** | 撤销是"编辑状态"而非"文件生命周期"；AI 与人类共享撤销栈是产品核心（人机同台），值得独立域 |
| D2 | 插件排序接口形态 | **`plugin.setIndex(trackId, pluginIndex, newIndex)`** | 声明式目标位置，客户端无需推算相对步长；配套 `plugin.list` 提供排序前置（链上插件枚举） |
| D3 | 事件推送 | **预留**（§8） | 涉及订阅模型与协议层扩展，独立成期；事件名提前定案保证兼容 |
| D4 | 错误码 | **引入 -32000 系领域码**（§5.2） | 标准码语义唯一、不被资源错误污染；领域码让客户端可编程处理 |
| D5 | 片段域 | **独立 `clip.*`** | 片段是时间轴上独立于轨道的对象；`trackId+clipIndex` 定位是当前实现模型的契约，未来片段独立化不改签名 |
| D6 | 插件参数契约 | `trackId` 必填文档化 | 契约显式：参数表即规范，文档与实现不可脱节 |
| D7 | 枚举命名 | 统一 `list`（`track.list`/`clip.list`/`plugin.list`/`automation.getParams`/`system.listMethods`） | 动词表统一，避免同类接口动词混用 |

