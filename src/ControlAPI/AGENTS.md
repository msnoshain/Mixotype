# ControlAPI 模块指南（AI 控制层）

> 本文件是 `src/ControlAPI/` 模块的工作手册：模块职责、文件结构、关键机制（JSON-RPC 分发/音频监听）与开发状态。**接口契约（全部方法/参数/错误码）的唯一权威是本文档的配套文档 [ControlApi.md](ControlApi.md)**——新增/修改 RPC 方法必须先在该文档定案契约再实现。
> 全局约定（三类线程总表、全部红线、构建、已知限制）见 [../../docs/Agents.md](../../docs/Agents.md)；引擎侧机制见 [../Audio/AGENTS.md](../Audio/AGENTS.md)；工程侧见 [../App/AGENTS.md](../App/AGENTS.md)。

## 1. 模块职责

AI 控制层：TCP JSON-RPC 2.0 服务器（`JsonRpcServer`）、方法注册表分发（`CommandDispatcher`/`MethodRegistry`/`RpcMethod`）、类型安全参数校验（`Params`）、依赖注入与资源助手（`ExecutionContext`）、主输出音频监听（`AudioMonitor`）。产品核心定位"AI 是第一类用户"的实现层——AI agent 经此实时操作混音并监听结果。

**模块边界**：本模块不直接修改引擎状态——方法实现调用引擎/工程公开 API（内部经 `runTopologyUpdate` 跳转消息线程）；不持有图拓扑。接口设计蓝图、标记约定（✅/➕/△）、错误码体系与全部方法参考见 [ControlApi.md](ControlApi.md)。

## 2. 文件结构（每个文件的职责）

```
src/ControlAPI/
├── JsonRpcServer.h/cpp       # TCP 服务器：逐行 JSON-RPC 2.0（非阻塞读、客户端线程、全量 join）
├── CommandDispatcher.h/cpp   # 注册表分发：查找方法→契约校验→执行→错误信封（串行化）
├── RpcMethod.h               # 方法抽象基类 + RpcError 异常 + ParamSchema 参数契约 + -32000 系领域错误码
├── Params.h/cpp              # 类型安全参数解析器（validateParams 按契约校验）
├── MethodRegistry.h          # 方法名 → RpcMethod 注册表（构造时注册，重复注册断言）
├── ExecutionContext.h/cpp    # 依赖注入（Engine/PluginFactory/ProjectManager/设备/监听）+ requireTrack 等资源助手
├── Methods.h                 # 各域注册函数声明
├── methods/                  # 按域分组的方法实现（每方法一个 RpcMethod 子类 + 注册一行；9 域方法）
│   ├── ProjectMethods.cpp        ├── HistoryMethods.cpp
│   ├── TransportMethods.cpp      ├── TrackMethods.cpp
│   ├── ClipMethods.cpp           ├── PluginMethods.cpp
│   ├── AutomationMethods.cpp     ├── AudioMethods.cpp
│   └── SystemMethods.cpp
└── AudioMonitor.h/cpp       # 主输出 → 环形缓冲（AI 监听；记录通道/采样率/容量供 getMonitorInfo）
```

新增 `.cpp` 必须加入 `CMakeLists.txt` 的 `target_sources()`（全局约定，见 docs/Agents.md §6）。

## 3. 关键机制

### 3.1 JSON-RPC 控制层（传输与分发）

- 协议：换行分隔的 JSON-RPC 2.0（端口 9832，监听 `127.0.0.1`）；`StreamingSocket` 非阻塞读。客户端读循环：`waitUntilReady(true, 100)` 等待**可读**（socket 几乎总是可写，等可写会让循环在无数据时满转烧 CPU）+ `read(false)` 非阻塞读；**`read` 返回 0（对端关闭）或 <0（读错误）一律 break 断开**（JUCE 对 EAGAIN 返回 -1、仅 EOF 返回 0）——否则关闭的连接保持"可读"状态，循环以 100% CPU 空转（Linux 实测触发：冒烟测试的 nc 连接退出后两个客户端线程各烧满一核）。监听 socket 是服务器成员：`waitForNextConnection` 的 `accept` 为阻塞模式，`stop()` 关闭监听 socket 唤醒它（否则线程与 `join` 永久挂起、退出卡死）。
- **客户端线程全量 join**：`stop()` 先 join 服务线程，再关闭全部存活客户端 socket（唤醒阻塞读）并 join 每个客户端线程，随后才销毁 dispatcher——detached 客户端线程会在 shutdown 后引用已析构的 dispatcher（use-after-free）。客户端不发 `\n` 时缓冲上限 1 MiB，超限断开。
- `CommandDispatcher::dispatch` 全程持 `commandLock` 串行化所有命令（多客户端不并发改引擎）；再叠加 engineLock/controlLock 与 UI 线程协调。
- **方法注册表分发**：每个方法是一个 `RpcMethod` 子类（`methods/` 按域分组），在 `MethodRegistry` 按完整方法名注册（`registry.add<XxxMethod>("track.create")`，重复注册断言）。`dispatch` 流程固定：解析请求 → 注册表查找（未命中 `-32601`）→ `validateParams` 按方法的 `ParamSchema` 契约校验（缺必填/类型不符 → `-32602`）→ `execute(ctx, params)` → 捕获 `RpcError` 统一转错误信封。`params` 缺省等价于 `{}`（JSON-RPC 2.0 规范）。资源不存在等领域错误经 `ExecutionContext::requireTrack` 等助手抛出 `-32000` 系领域码（TrackNotFound/PluginNotFound/...，见 ControlApi.md §5）。新增方法 = 一个 `RpcMethod` 子类 + 一行注册，不触碰分发主逻辑（三步流程见 ControlApi.md §9.3）。
- 方法分组：`project.*` `history.*` `transport.*` `track.*` `clip.*` `plugin.*` `automation.*` `audio.*` `system.*`（完整清单见 ControlApi.md §3）。
- 语义：读操作同步返回；变更操作（自动化）入队后立即确认（fire-and-confirm）；`project.load` 等重操作要求传输停止。
- 无效 JSON 返回 `-32700`（id null）。
- 完整协议（请求/响应格式、多行响应括号平衡读取、参数契约、单位约定）与错误码体系见 ControlApi.md §4/§5。

### 3.2 音频监听（AudioMonitor）

- `RingBuffer<float>`：SPSC，留一格区分满/空；生产者=音频线程，消费者=AI 进程线程。
- `AudioMonitor`：交错缓冲在 `startMonitoring` 时**预分配**（音频线程零分配）；`Engine` 播放分支每 block 写入主输出；`audio.startMonitor/stopMonitor/getBufferStats` 由 RPC 控制。
- 跨进程共享内存（完整形态）**未实现**——当前为进程内环形缓冲，`audio.readBuffer` 为 △ 预留，见 docs/Agents.md §7.2。

## 4. 本模块的线程约束与红线

- `dispatch` 在 **RPC 客户端线程**执行，持 `commandLock` 全程串行。
- 方法内禁止**直接改 graph 拓扑**（轨道/插件增删）——引擎 API（`addTrack`/`removePluginFromTrack` 等）内部经 `runTopologyUpdate` 跳转消息线程执行，方法实现直接调用引擎公开 API 即可。
- 插件实例化（`track.addPlugin`）必须发生在消息线程——`PluginFactory::createPlugin` 内部处理线程跳转与超时防御（见 ../PluginHost/AGENTS.md §3.2），方法实现直接调用。
- 自动化写入走 lock-free 命令队列（`Engine::enqueueCommand`），音频线程在下个 block 应用——方法实现无需关心。
- 资源查找统一用 `ExecutionContext` 助手（`requireTrack` 等），错误码全局一致，禁止手写 `if (track == nullptr) return makeError(...)` 式锅炉板。
- 完整红线清单见 docs/Agents.md §6（全局权威）。

## 5. 开发状态（已实现）

- **Control API**：JSON-RPC 2.0 over TCP（端口 9832），方法注册表架构（9 域方法，全量清单见 ControlApi.md §3）、`ParamSchema` 契约校验（-32602）、`RpcError` 统一错误信封、资源类错误用 `-32000` 系领域码；RPC 同步修改自动进共享撤销栈（异步 automation 除外）——接口设计与使用手册见 [ControlApi.md](ControlApi.md)（新增/修改 RPC 方法先在该文档定案契约再实现）

## 6. 相关文档

| 文档 | 关系 |
|------|------|
| [../../docs/Agents.md](../../docs/Agents.md) | 全局工作手册：线程模型总表（§4）、全部红线（§6）、已知限制（§7.2） |
| [ControlApi.md](ControlApi.md) | **接口唯一权威**（同目录）：方法参考/错误码/设计决策；接口增改先在此定案 |
| [../Audio/AGENTS.md](../Audio/AGENTS.md) | 引擎侧机制（自动化写路径、图拓扑约束） |
| [../App/AGENTS.md](../App/AGENTS.md) | `project.*`/`history.*` 的工程侧实现 |
| [../PluginHost/AGENTS.md](../PluginHost/AGENTS.md) | `system.*`/`plugin.*` 的插件侧实现 |
| [../Utils/AGENTS.md](../Utils/AGENTS.md) | `RingBuffer`（SPSC 环形缓冲，音频监听数据面） |
