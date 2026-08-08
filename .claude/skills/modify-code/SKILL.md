---
name: modify-code
description: 修改 Mixotype 项目代码的规范流程。当用户提出任何代码修改/新增功能/修复 bug/调整 UI 的请求时使用：先读 docs/Agents.md 定位，按改动类型读对应 docs/ 文档，再动手写代码，最后构建验证并询问提交。
---

# Mixotype 代码修改流程

Mixotype 的文档体系是分层设计的：**动手前先读 docs/Agents.md（会话地图），按改动类型再读对应文档，不要通读全部文档**。本文档把这条规则固化为流程，保证每次修改都建立在正确依据上。

## 流程总览

```
收到修改请求
  │
  1. 读 docs/Agents.md（未读过时）——定位：结构速览 §3、线程模型 §4、红线 §6、开发状态 §7
  │
  2. 按改动类型查"文档决策表"（下表）→ 读对应文档的对应章节
  │
  3. 对照 src/ 目录结构与现有代码风格（相邻文件先看再写）
  │
  4. 写代码（遵守红线 §6 + 工作约定 §2）
  │
  5. 构建验证：cmake --build build --config Debug
  │
  6. 同步文档：按 docs-edit 技能流程更新 docs/ 与 docs/Agents.md（功能有增删改时必须检查）
  │
  7. 询问用户是否 git 提交，同意后提交（英文信息、无 AI 署名）
```

## 1. 必读：docs/Agents.md

会话开始（或收到修改请求时若未读过）先读 `docs/Agents.md`——它包含：

- **§3 代码工程结构**：目录速览（代码在哪、依赖怎么走）+ 核心机制速览表（含各机制对应架构文档章节）
- **§4 线程模型**：三类线程职责边界、共享数据保护方式、锁顺序——并发代码的基石
- **§6 红线**：音频线程禁锁/禁分配/禁 I/O、延迟回收（graveyard）模式、拓扑更新必须经消息线程、UI 必须走 token、CMake 约定、JUCE 9 API 差异
- **§7 开发状态**：已实现/未实现清单（避免重复实现或假设不存在的能力）
- **§9 文档导航决策表**：按改动类型选文档

## 2. 文档决策表（改动前必查）

| 改动类型 | 必读文档 | 要点 |
|---------|---------|------|
| 任何改动 | `docs/Agents.md` | 定位、结构、线程模型、红线 |
| UI 视觉/布局/控件/颜色/字体 | `docs/UiDesign.md` | **唯一权威**：token 在 `MixotypeLookAndFeel`（§9 代码实现映射），**禁止硬编码样式/魔法数值**；差异记录 §10 也要看（含踩坑历史） |
| 新增/修改 RPC 方法 | `docs/ControlApi.md` | **先在此定案契约再实现**（§6 参数表 + §9 三步流程）；注意同步/异步方法进不进撤销栈的规则 |
| 工程保存/加载/导出/撤销 | `docs/ProjectFileFormat.md` | `.mxp` 格式规范 |
| 引擎/线程/图/延迟回收/任一机制 | `docs/Architecture.md` | 线程模型 §3、机制细节 §4（含各小节）、红线原理 §5、已知限制 §6 |
| 理解产品定位 | `docs/ProductIntroduction.md` | 非开发场景一般不读 |
| 布局预览参考 | `docs/prototypes/` | HTML 原型，仅供追溯 |

> 文档与实际实现脱节时：**以代码为准**，并同步修正文档（docs/Agents.md §2 约定 2——文档是后续 agent 的权威依据，脱节会造成误导）。

## 3. 看代码再写码

- 用 docs/Agents.md §3.1 目录速览定位文件位置（UI 按功能域分子目录：`Common/` `Windows/` `Arrangement/` `Mixer/` `TrackList/` `Browser/` `Transport/`）
- **写代码前先看相邻代码的风格**：命名、注释密度（注释说明"为什么"而非"是什么"）、函数长度、封装习惯
- 涉及并发时对照 docs/Agents.md §4 保护方式总表，确认共享数据用什么保护、谁写谁读
- 涉及 JUCE 9 API 时**先 grep 本地 JUCE 头确认签名**（`src/ThirdParty/JUCE/`），旧 API（`GainProcessor`/`setBypassed`/`prepare()` 等）已移除

## 4. 写代码红线（docs/Agents.md §6 摘要）

- **音频线程**：禁锁、禁分配、禁 I/O；跨线程用原子或 lock-free 队列；UI↔引擎用 `MessageManager::callAsync`
- **延迟回收**：被音频线程引用的对象换出后一律延迟销毁，绝不立即 delete
- **拓扑更新**：graph 变更必须经 `Engine::runTopologyUpdate`（消息线程），不得持 engineLock 等消息线程
- **UI**：样式一律引用 `MixotypeLookAndFeel` token；**控件状态是引擎状态的投影**——其他途径（RPC/右键菜单/自动化）改变参数后控件必须能更新（轮询或事件驱动）
- **CMake**：新增 `.cpp` 必须加进 `CMakeLists.txt` 的 `target_sources()`；头文件 `#pragma once` + `JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR`；相对路径 include
- **不重复造轮子**：重复两次以上的逻辑抽函数；不要过度设计

## 5. 构建验证（每次改动后必做）

```powershell
$cmake = "D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --build build --config Debug
```

- 确认无错误（C4819 编码警告可忽略）
- 涉及 UI 布局/视觉的验证：**启动程序让用户查看效果**（不要截图分析）——`build/Mixotype_artefacts/Debug/Mixotype.exe`
- 涉及 RPC 的可冒烟：连 `127.0.0.1:9832` 逐行发 JSON-RPC

## 6. 同步文档

代码改动势必要同步文档——文档编辑的规范流程（红线、命名/引用约定、**无历史措辞原则**）见 **docs-edit** 技能：先定位内容归属哪份文档，编辑时只陈述当前标准，不写"经用户反馈""迭代"等历史措辞。每次功能增删改后检查并更新（如需要）：

- `docs/Agents.md`：§3 结构速览、§7 开发状态（功能清单）
- `docs/Architecture.md`：功能清单、线程模型、已知限制
- 改动类型对应的规范文档（UiDesign / ControlApi / ProjectFileFormat）

## 7. 收尾：询问提交

修改确认无误后**立即询问用户是否提交**（不积压）。提交要求：

- 提交信息**英文**，风格与既有提交一致（`feat:`/`fix:`/`docs:`/`chore:` 前缀 + 单行主题）
- **不得包含任何 AI 协作署名**（无 `Co-Authored-By`，不提 AI/agent 协作措辞）
