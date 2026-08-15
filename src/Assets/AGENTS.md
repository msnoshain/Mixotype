# Assets 模块指南（自产资源）

> 本文件是 `src/Assets/` 模块的工作手册：资源内容、维护规则与红线。改动本模块前必读。
> 全局约定见 [../../docs/Agents.md](../../docs/Agents.md)；字体/图标规格见 [../UI/UiDesign.md](../UI/UiDesign.md) §3.1/§7；翻译表规范见 [../Utils/I18n.md](../Utils/I18n.md)。

## 1. 模块内容

自产资源（非第三方；新增自产资源放此处）：

```
src/Assets/
├── logo.png                  # 产品图标 1024×1024（CMake ICON_BIG 配置期生成平台图标——Windows icon.ico 嵌入 exe / macOS .icns；构建时 POST_BUILD 拷贝到 exe 目录供 UI 惰性加载）
├── lang/                     # UI 翻译表（.juce 文本，构建拷贝到 exe 目录 lang/；英文是源语言无需翻译表）
└── svg_icon/                 # 图标 SVG 源件（轨道类型图标 audio/fx/group 与图钉 pin，Tabler outline；转译为 JUCE Path 入库 UiHelpers，仅作交付源件、非运行时资源，见 UiDesign.md §7.5/§7.5b）
```

## 2. 维护规则（红线）

1. **勿删** `logo.png`、`lang/` 翻译表、`svg_icon/` 源件——它们是构建复制命令（`ICON_BIG`/POST_BUILD）与图标转译链的输入；删除会破坏 exe 平台图标、UI 图标与语言切换（全局红线，见 docs/Agents.md §6）。
2. **改 UI 字符串必须同步 `lang/zh-CN.juce`**：key 与代码中的英文原文**逐字符一致**（大小写、占位符、转义）；新增语言 = 放一个 `<文件名>.juce` + 在 `src/Utils/I18n.cpp` 的 `knownLanguages` 表登记（流程见 ../Utils/I18n.md §4）。
3. **新增/替换图标**：SVG 放入 `svg_icon/`，用 `tools/svg2juce.py` 生成 Path 代码（Python 3、无第三方依赖、不入构建：`python tools/svg2juce.py icon.svg [...]`），核对后补进 `UiHelpers` 对应 Path 函数（轨道类型进 `trackTypePath`，其他用途另建独立 Path，见 UiDesign.md §7.5/§7.5b），并同步更新 UiDesign.md §7 的素材清单与 Path 构造表。
4. **运行目录分发模式**：logo/翻译表是运行目录资源文件（不嵌入 exe），构建 POST_BUILD 拷贝、运行时惰性加载、缺失回退——勿改为二进制数据嵌入（会拖慢每次构建，见 UiDesign.md §7.4）。
5. 字体文件（MiSans）位于 `src/ThirdParty/Fonts/`（第三方资源，授权见 `MiSans-LICENSE.txt`），不在本模块——同样勿删。

## 3. 相关文档

| 文档 | 关系 |
|------|------|
| [../../docs/Agents.md](../../docs/Agents.md) | 全局工作手册：红线（§6）、构建（§5） |
| [../UI/UiDesign.md](../UI/UiDesign.md) | 产品图标双通道分发（§7.4）、轨道类型图标/图钉（§7.5/§7.5b）、字体（§3.1） |
| [../Utils/I18n.md](../Utils/I18n.md) | 翻译表格式与新增语言流程 |
| [../Utils/AGENTS.md](../Utils/AGENTS.md) | `I18n` 实现（lang/ 目录扫描与安装） |
