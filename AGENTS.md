# Mixotype 项目指引

Mixotype 是面向 AI 自动混音研究的数字音频工作站（DAW）：**AI agent 是第一类用户**（TCP 9832 JSON-RPC 实时操作 + 环形缓冲实时监听），人工在 GUI 与 AI 同台协作。技术栈 C++17 + JUCE 9 + CMake，Windows 为主、Linux（WSL2 实测）可构建。

## 开始任何工作前

先读 [docs/Agents.md](docs/Agents.md)——项目工作手册：定位（§1）、代码结构速览（§3）、线程模型（§4）、全部红线（§6）、开发状态（§7）与按改动类型选择文档的决策表（§9）。

## 文档体系：按源码模块分置，按需阅读（不要通读全部文档）

文档已按源码目录拆分：**docs/ 只放全局文档**（工作手册、开发环境、产品介绍、HTML 原型）；**每个源码目录内放该模块的 `AGENTS.md` 与其配套规范文档**。各模块 `AGENTS.md` 是该模块代码的权威说明；改哪个模块就读哪个目录的文档。

| 改动类型 | 必读 |
|---------|------|
| 任何改动 | [docs/Agents.md](docs/Agents.md)（§3 结构 / §4 线程 / §6 红线 / §9 决策表） |
| UI 视觉/布局/控件/颜色/字体 | [src/UI/UiDesign.md](src/UI/UiDesign.md)（唯一权威）+ [src/UI/AGENTS.md](src/UI/AGENTS.md) |
| UI 字符串/新增语言 | [src/Utils/I18n.md](src/Utils/I18n.md) |
| 新增/修改 RPC 方法 | [src/ControlAPI/ControlApi.md](src/ControlAPI/ControlApi.md)（**先在此定案契约再实现**） |
| 工程保存/加载/导出/撤销 | [src/App/ProjectFileFormat.md](src/App/ProjectFileFormat.md) + [src/App/AGENTS.md](src/App/AGENTS.md) |
| 引擎/图/延迟回收/自动化/片段 | [src/Audio/AGENTS.md](src/Audio/AGENTS.md) |
| 插件扫描/实例化 | [src/PluginHost/AGENTS.md](src/PluginHost/AGENTS.md) |
| 应用入口/工程管理 | [src/App/AGENTS.md](src/App/AGENTS.md) |
| 通用工具/队列/日志/崩溃 | [src/Utils/AGENTS.md](src/Utils/AGENTS.md) |
| 资源文件（logo/lang/svg_icon） | [src/Assets/AGENTS.md](src/Assets/AGENTS.md) |
| 开发环境/工具链/环境问题 | [docs/DevelopmentEnvironment.md](docs/DevelopmentEnvironment.md) |
| 产品定位（对外介绍） | [docs/ProductIntroduction.md](docs/ProductIntroduction.md) |
| 布局预览 | [docs/prototypes/](docs/prototypes/)（HTML 原型，仅供追溯） |

规则：文档与实际实现脱节时，**以代码为准并同步修正文档**（docs/Agents.md §2 约定 2）；每次功能增删改后检查全部相关文档是否需要同步。

DSH 会话中可加载工作区 skill **`mixotype`**（docs/Agents.md 的 agent 速览卡：定位/决策表/红线/构建/流程），配套流程 skill 见 `.dsh/skills/`（`mixotype-modify-code`、`mixotype-docs-edit`、`mixotype-docs-check`、`mixotype-docs-clean`、`mixotype-code-clean`、`mixotype-release`）。
