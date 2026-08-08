# Mixotype UI 设计规范 v1.1

> **本文档是 UI 视觉与布局的唯一权威规范**：整合了早期设计文档（`design-language.md` 设计语言、`design-notes.md` 设计决策——UI 设计初期的头脑风暴产物，关键信息已并入本文档，原目录已删除）与 HTML 原型（`docs/prototypes/*.html`）以及实现落地时的全部实际决策（字体分发、禁止文本压缩、轨道条宽度等，见 [§10 差异记录](#10-与早期设计文档的差异记录)）；设计意图溯源见 [§11](#11-设计决策溯源)。
> **任何涉及 UI 的代码更改必须符合本文档**；代码实现位置与 token 名称见 [§9 代码实现映射](#9-代码实现映射)。
> 配套文档：[Architecture.md](Architecture.md)（架构权威）、[ControlApi.md](ControlApi.md)。

---

## 目录

1. [设计原则](#1-设计原则)
2. [颜色系统](#2-颜色系统)
3. [字体系统](#3-字体系统)
4. [间距与栅格系统](#4-间距与栅格系统)
5. [控件设计规范](#5-控件设计规范)
6. [Resize 与布局规则](#6-resize-与布局规则)
7. [图标与矢量元素](#7-图标与矢量元素)
8. [面板级视觉细则](#8-面板级视觉细则)
9. [代码实现映射](#9-代码实现映射)
10. [与早期设计文档的差异记录](#10-与早期设计文档的差异记录)
11. [设计决策溯源](#11-设计决策溯源)

---

## 1. 设计原则

| 原则 | 说明 |
|------|------|
| **极客美学** | 深色基底、高对比度信息、代码编辑器般的密度感 |
| **性能优先** | 无过渡动画，所有视觉变化即时响应；控件绘制路径最短 |
| **信息密度** | 专业软件的信息密度优先于呼吸感，但通过层级区分保持可读性 |
| **功能色彩** | 颜色承载语义（状态、选择、操作反馈），不做装饰用途 |
| **高DPI适配** | 所有尺寸基于物理像素，布局使用相对比例，支持缩放 |

---

## 2. 颜色系统

### 2.1 基础色板（三层背景体系）

| Token | 十六进制 | JUCE 常量 | 用途 |
|-------|---------|-----------|------|
| `--bg-base` | `#121218` | `backgroundColour` | 窗口背景、编排视图 lane 底色 |
| `--bg-panel` | `#1A1A24` | `panelColour` | 面板背景（轨道列表、混音台、插件浏览器、菜单栏、工具栏、标尺、缩放条） |
| `--bg-surface` | `#22222E` | `surfaceColour` | 控件底层（按钮常态、输入框、ComboBox、插槽、滑杆轨道） |
| `--bg-elevated` | `#2A2A38` | `elevatedColour` | 弹出层（弹窗、下拉菜单、工具提示） |
| `--bg-hover` | `#303040` | `hoverColour` | 悬停状态背景、拖拽分割条 |
| `--bg-active` | `#38384A` | `activeColour` | 按下/选中状态背景 |

### 2.2 主题色（可修改——换主题只改这一处）

| Token | 十六进制 | JUCE 常量/方法 | 用途 |
|-------|---------|---------------|------|
| `--accent` | `#6C5CE7` | `accentColour` | 主强调色：滑块填充、选中态、激活开关、自动化曲线、循环区、选中边框 |
| `--accent-hover` | `#7E6FF0` | `accentHover()` = `accentColour.brighter(0.08f)` | 强调色悬停态（**计算派生**） |
| `--accent-muted` | `#6C5CE7` @ 25% | `accentMuted(alpha=0.25f)` = `accentColour.withAlpha(alpha)` | 选中行背景、焦点环、拖拽手柄悬停（**计算派生**） |
| `--text-on-accent` | `#FFFFFF` | `textOnAccent()` | 强调色背景上的文字（**计算派生**） |

> 换主题流程：仅修改 `MixotypeLookAndFeel::accentColour` 常量，其余 accent 系颜色全部自动跟随。

### 2.3 功能状态色（语义化，禁止他用）

| Token | 十六进制 | JUCE 常量 | 语义 |
|-------|---------|-----------|------|
| `--state-success` | `#00C853` | `stateSuccess` | 正常/就绪；峰值表绿色段 |
| `--state-warning` | `#FFB300` | `stateWarning` | 信号接近削波；峰值表黄色段 |
| `--state-error` | `#FF5252` | `stateError` | 错误/**静音激活**、**播放头** |
| `--state-solo` | `#FFD740` | `stateSolo` | **独奏激活**（其上文字用 `#1A1A24` 深色保证对比） |
| `--state-bypass` | `#FF8A65` | `stateBypass` | **插件旁路激活** |

### 2.4 文字层级色

| Token | 十六进制 | JUCE 常量 | 用途 |
|-------|---------|-----------|------|
| `--text-primary` | `#E8E8F0` | `textColour` | 主要文字（轨道名、标签、数值、列表项） |
| `--text-secondary` | `#9898AC` | `textSecondary` | 次要文字（面板标题、区域标签、菜单项常态、开关关闭态） |
| `--text-tertiary` | `#606078` | `textTertiary` | 禁用态文字、占位符、标尺刻度线 |
| `--text-on-accent` | `#FFFFFF` | `textOnAccent()` | 强调色背景上的文字 |

### 2.5 边框与分割线

| Token | 十六进制 | JUCE 常量 | 用途 |
|-------|---------|-----------|------|
| `--border-subtle` | `#2A2A3A` | `borderSubtle` | 面板内部分割、标尺拍线 |
| `--border-default` | `#363648` | `borderColour` | 控件边框（按钮、ComboBox、插槽、TextEditor） |
| `--border-focus` | `#6C5CE7` | `accentColour` | 焦点环（TextEditor 聚焦边框） |
| `--divider` | `#282838` | `dividerColour` | 区域分割线（1px：菜单栏底、面板间、行间、两行式行底） |

### 2.6 颜色状态映射（控件级）

| 状态 | 背景 | 文字 | 边框 |
|------|------|------|------|
| 常态 | `--bg-surface` | `--text-primary` | `--border-default` |
| 悬停 | `--bg-hover` | `--text-primary` | `--border-default` |
| 按下 | `--bg-active` | `--text-primary` | `--border-focus` |
| 选中/激活（toggle on） | `--accent`（或功能色） | `--text-on-accent` | `--accent`（或功能色） |
| 禁用 | `--bg-surface` | `--text-tertiary` | `--border-subtle` |
| 聚焦 | `--bg-surface` | `--text-primary` | `--border-focus` |

---

## 3. 字体系统

### 3.1 字体族（单一字体，运行目录资源文件）

**全 UI 使用 MiSans（北京小米移动软件有限公司，免费商用，授权见 `src/ThirdParty/Fonts/MiSans-LICENSE.txt`）**：

- **特性**：专为屏幕 UI 设计的现代黑体，中文笔画方正、西文清晰舒展；**数字等宽（tabular）**，BPM/播放位置/时间刻度等数值列对齐不受影响（选型原因见 §10 #1）
- **分发与加载**：**运行目录资源文件，不嵌入 exe**（§10 #15）——构建时 CMake `POST_BUILD` 将两个 TTF（Regular 7.9MB + Bold 7.8MB）复制到 exe 目录，发布时须与 exe 同目录；`getUiTypeface` 惰性从 **exe 目录**读取（`hostApplicationPath` 所在目录，`loadFileAsData` + `Typeface::createSystemTypefaceFor`，首次调用解析并缓存 Typeface），**文件缺失时回退系统字体**并记一次日志
- **字重**：Regular 与 Bold 两字重——bold 请求直接加载 Bold TTF（非合成加粗）

### 3.2 字号阶梯（JUCE 常量）

| Token | 字号 | JUCE 常量 | 用途 |
|-------|------|-----------|------|
| `--text-xs` | 13px | `fontXs`（兼容名 `smallFontSize`） | 最小辅助文字（M/S/B 开关、片段标签） |
| `--text-sm` | 14px | `fontSm`（兼容名 `labelFontSize`） | 控件内标签、区域标题、面板标题、插槽文字、菜单项、下拉框 |
| `--text-base` | 15px | `fontBase` | 主要文字（列表项、按钮、菜单栏、轨道名加粗时） |
| `--text-md` | 16px | `fontMd` | 次要标题、轨道名 |
| `--text-lg` | 18px | `fontLg`（兼容名 `headerFontSize`） | 重要数值（播放位置、BPM） |
| `--text-xl` | 20px | `fontXl` | 大数值（规范预留） |
| `--text-title` | 40px | `fontTitle` | 欢迎页大标题问候语（§8.7） |

> **全局字号七档**：13/14/15/16/18/20/40px（较原始设计整体 +2px，见 §10 差异记录 #14；40px 为欢迎页大标题档，初版 28px 经用户反馈加大，差异记录 #33）。换挡只需改 `MixotypeLookAndFeel` 对应常量；控件固定高度已随字号联动（插槽 26px、行高 24px、名称区 26px 等，见 §5/§6 各表）。

### 3.3 字重与渲染规则

**字重分级**（MiSans 实际字重；分级用途来自早期设计意图，见 §11.7）：

| 字重 | 值 | 用途 |
|------|-----|------|
| Regular | 400 | 默认文字 |
| Medium | 500 | 轨道名（§5.7） |
| SemiBold | 600 | 面板标题、区域标签、分组标题（TRACKS/MIXER、INSERT/SENDS、BPM/Snap、插件浏览器分组，见 §5.7/§5.12） |
| Bold | 700 | 数值显示与强调（播放位置、BPM、轨道名加粗时；`juce::Font::bold` 标志） |

- 文字全部抗锯齿渲染（JUCE 默认开启），保证高密度界面下文字清晰（见 §11.7）
- **禁止文本水平压缩**：`MixotypeLookAndFeel` 构造时调用 `juce::Font::setDefaultMinimumHorizontalScaleFactor(1.0f)`——JUCE 默认 0.7 会把超宽文本水平压缩（"被压窄"），规范强制 1.0：超宽文字以自然宽度渲染、尾部干净截断（DAW 标准行为）
- 按钮字体按文字分派（`getTextButtonFont`）：`Play/Pause/Stop/Loop/All/Vendor/Type` → 14px；其余（含轨道头 "+" 加号按钮）→ 15px
- ComboBox 文字：`getComboBoxFont` → 14px（轨道名/参数名含中文时仍由内嵌字体渲染）
- 弹窗菜单：`getPopupMenuFont` → 15px

---

## 4. 间距与栅格系统

### 4.1 基础栅格

**基础单位 4px**（所有间距为 4 的整数倍；避免亚像素渲染模糊）。

### 4.2 间距层级（JUCE 常量）

| Token | 值 | JUCE 常量 | 用途 |
|-------|-----|-----------|------|
| `--space-1` | 4px | `space1` | 控件内最小间距（文字与边框） |
| `--space-2` | 8px | `space2` | 控件组内间距（标签与输入框、传输栏控件间距） |
| `--space-3` | 12px | `space3` | 相关控件组间距 |
| `--space-4` | 16px | `space4` | 区域内边距 |
| `--space-5` | 20px | `space5` | 面板内边距（音频设置弹窗） |
| `--space-6` | 24px | `space6` | 面板间间距（传输栏组间距） |
| `--space-8` | 32px | `space8` | 主要区域间距（预留） |

### 4.3 圆角（JUCE 常量）

| Token | 值 | JUCE 常量 | 用途 |
|-------|-----|-----------|------|
| `--radius-sm` | 2px | `radiusSm` | 滚动条滑块、插槽、片段 |
| `--radius-md` | 3px | `radiusMd`（兼容名 `cornerRadius`） | 按钮、输入框、ComboBox、弹窗底色块 |
| `--radius-lg` | 4px | `radiusLg` | 面板、弹窗（预留） |
| `--radius-xl` | 6px | `radiusXl` | 大面板、卡片（预留） |

> 极客风格：统一微圆角（≤3px 为主），不做大圆角卡片。

### 4.4 分割线

| 类型 | 粗细 | 颜色 | 用途 |
|------|------|------|------|
| 细分割线 | 1px | `--divider` | 区域内部分隔（菜单栏底、行间、面板边、标尺底、混音台通道条间） |
| 控件边框 | 1px | `--border-default` | 控件描边 |
| 拖拽分割条 | 4px | `--bg-hover`（悬停 `--accent-muted`） | 混音台 insert/send 高度分割条 |

---

## 5. 控件设计规范

### 5.1 TextButton（文本按钮）

| 属性 | 值 |
|------|-----|
| 最小高度 | 24px |
| 内边距 | 8px 12px |
| 圆角 | 3px |
| 背景 | `--bg-surface`；悬停 `--bg-hover`；按下 `--bg-active`；选中（toggle on）`--accent` |
| 文字 | `--text-primary`；选中态 `--text-on-accent` |
| 边框 | 1px `--border-default`；选中态 `--accent` |
| 字体 | 等宽，按文字分派（§3.3） |

### 5.2 ToggleButton（开关按钮）

| 属性 | 值 |
|------|-----|
| 尺寸 | M/S 按钮 32×24px（混音台与轨道头，§6.4 左对齐）、Follow 24×24px 方形（图示按钮，§6.8） |
| 圆角 | 3px |
| 关闭态 | `--bg-surface` 背景 + `--text-secondary` 文字 + `--border-default` 边框 |
| 开启态 | **功能色**背景 + `--text-on-accent` 文字 + 功能色边框 |

**功能色分派**（按按钮文字，`drawToggleButton`）：

| 文字 | 开启态背景 | 开启态文字 |
|------|-----------|-----------|
| `M`（静音） | `--state-error` 红 | 白 |
| `S`（独奏） | `--state-solo` 黄 | `#1A1A24` 深色 |
| 其他（`Follow` 等） | `--accent` 主题色 | 白 |

文字字号 13px Bold 等宽；按钮文字放不下时回退 ON/OFF。

### 5.2b CheckBox（复选钮——表单选项）

| 属性 | 值 |
|------|-----|
| 结构 | 左侧 14×14 方框 + 右侧标签文字（间距 8px），行内垂直居中 |
| 方框 | 3px 圆角（`--radius-md`）；未勾选 `--bg-surface` 填充 + `--border-default` 边框；勾选 `--accent` 填充 + 白色对勾（两段折线，1.8px 描边） |
| 文字 | 等宽 13px 左对齐；未勾选 `--text-secondary`，勾选 `--text-primary` |
| 交互 | 同 ToggleButton（点击切换勾选态） |
| 使用处 | 新建工程对话框的拷贝策略（§8.5）；自动化参数选择器的行内复选沿用 §8.5 同规格绘制 |

样式分派：`MixotypeLookAndFeel::drawToggleButton` 对命名（`setName`）为 `"CheckBox"` 的 ToggleButton 绘制此样式，其余走 §5.2 功能色分派（差异记录 #35）。

### 5.3 ComboBox（下拉框）

| 属性 | 值 |
|------|-----|
| 高度 | 22px（混音台输出路由 24px） |
| 圆角 | 3px |
| 内边距 | 4px 8px |
| 背景/边框 | `--bg-surface` + 1px `--border-default` |
| 文字 | `--text-primary`，等宽 14px |
| 箭头 | 右侧 10px 区域，6×4px chevron，`--text-secondary` |

**下拉菜单**：背景 `--bg-elevated`；选中项 `--accent-muted`；文字 `--text-primary`；字体等宽 13px。

### 5.4 LinearSlider（线性滑杆——推子/横向滑杆）

| 属性 | 值 |
|------|-----|
| 轨道 | 4px 宽、2px 圆角、`--bg-surface` |
| 填充 | `--accent` 90% 透明度；垂直推子**从底部**增长，横向滑块**从左端**增长 |
| 滑块 | 12×12px、3px 圆角、`--text-primary` 填充 |

**Pan 滑杆**（混音台）：额外绘制 50% 处 1px×8px `--text-tertiary` 中央刻度，accent 填充从中心向当前值方向延伸。

### 5.5 RotarySlider（旋钮，规范保留，当前未使用）

圆形 `--bg-surface` 轨道 + 3px `--accent` 弧线 + 2px `--text-primary` 指针，内缩 3px。

### 5.6 ScrollBar（滚动条）

| 属性 | 值 |
|------|-----|
| 按钮 | 隐藏（`areScrollbarButtonsVisible() = false`） |
| 滑槽 | 3px 圆角、`--bg-surface` 25% 透明度 |
| 滑块 | 3px 圆角；默认 12% 透明度、悬停 50%、按下 50%+亮化 |
| 最小滑块尺寸 | 4px |

粗细：主界面 14px（`scrollbarThickness`）；混音台视图 8px。

### 5.7 Label（标签）

| 类型 | 字号 | 字重 | 颜色 |
|------|------|------|------|
| 面板标题（TRACKS/MIXER） | 14px | SemiBold | `--text-secondary` |
| 区域标签（INSERT/SENDS 13px；BPM、Snap、Time Sig 14px） | 13/14px | SemiBold | `--text-secondary` |
| 数值显示（播放位置） | 18px | Bold | `--text-primary` |
| 轨道名 | 16px | Medium | `--text-primary` |
| 插槽文字 | 14px | Regular | `--text-primary` |

**通用规则**：所有 Label 不得水平压缩文本（`setMinimumHorizontalScale(1.0f)` 或依赖全局默认 1.0），超宽截断。

### 5.8 TextEditor（文本编辑器——重命名浮层/搜索框）

| 属性 | 值 |
|------|-----|
| 背景 | `--bg-surface` |
| 文字 | `--text-primary` |
| 边框 | 1px `--border-default`；聚焦时 `--accent` |
| 圆角 | 3px（重命名浮层 2px） |
| 字体 | 等宽（搜索框 15px，重命名浮层跟随宿主标签） |

### 5.9 InsertSlot / SendSlot（混音台插槽）

| 属性 | 值 |
|------|-----|
| 高度 | 26px（行距 28px = 26 + 2px 间距） |
| 背景/边框 | `--bg-surface` + 1px `--border-default`、2px 圆角 |
| 内边距 | 2px 6px |
| 文字 | 13px 等宽、`--text-primary`（14→13px，随通道条收窄，UiDesign.md §10 #41） |
| Bypass 指示灯 | **6px LED 圆点**（`BypassDot`，§10 #42）：热区 12px 宽 × 插槽全高、与名称间距 0（Label 内边距归零——JUCE 默认 5px 内边距曾使文本远离圆点）；**高亮 `--state-success` 绿 = 插件启用**，熄灭 `--text-tertiary` 灰 = 旁路；悬停/按下 1px 圆环（`--border-default`/`--accent`） |

### 5.10 菜单栏（Menu Bar）

| 属性 | 值 |
|------|-----|
| 高度 | 28px 固定（`menuBarHeight`） |
| 背景 | `--bg-panel` + 底部 1px `--divider` |
| 菜单项 | 等宽 15px、`--text-secondary`；悬停/展开 `--bg-hover` + `--text-primary`；左右内边距各 12px |

### 5.11 BPM 控件（走带栏，`TransportBar::BpmSpinBox` 合并控件）

| 部件 | 样式 |
|------|------|
| 标签 `BPM` | 等宽 14px Bold、`--text-secondary`，宽 40px |
| 合并控件整体 | 一个框体（与 ComboBox 同构）：`--bg-surface` 底 + 1px `--border-default` 边框 + 3px 圆角；78px 宽（文本区 64 + 箭头列 14）、28px 高、走带栏内垂直居中 |
| 数值文本 | 等宽 18px Bold（`--text-lg`）、`--text-primary`、透明背景无边框；点击直接编辑（回车提交 / Esc 放弃 / 失焦自动回退引擎值），文本区 64px 容纳 "120.0" 无省略号 |
| 上下箭头列 | 右缘 14px 窄列：上下两个 6×4 chevron（`--text-secondary`，与 ComboBox 箭头同构）各占半高，悬停半区 `--bg-hover` 高亮；文字/箭头 1px `--divider` 分隔线 |

### 5.12 插件浏览器（PluginBrowser）

| 属性 | 值 |
|------|-----|
| 搜索框 | 32px 高、3px 圆角、`--bg-surface` 背景 + `--border-default` 边框、等宽 15px、占位符 `--text-tertiary` |
| Tab 按钮 | 28px 高、等宽分布（间距 2px）；激活态 `--accent` + `--text-on-accent`（radio toggle） |
| 列表项 | 24px 行高、等宽 15px、`--text-primary` |
| 分组标题 | 14px SemiBold、`--text-secondary` |
| 选中项 | `--accent-muted` 背景 |

### 5.13 自定义风格窗体（ChromeWindow，§10 #18）

独立窗体的统一样式（取代原生标题栏）：**插件浮动窗口、音频设置弹窗**使用；后续新增独立窗体一律用本控件。

| 属性 | 值 |
|------|-----|
| 标题栏高度 | **26px** 固定（`ChromeWindow::titleBarHeight`，偏细，与菜单栏 28px 同级） |
| 标题栏背景 | `--bg-panel` + 底部 1px `--divider`（与菜单栏 §5.10 同构） |
| 产品图标 | **最左侧**，18px 方（标题栏高 − 2×4px 边距，垂直居中），`stretchToFit` 绘制（方图）；来源 = `DocumentWindow::setIcon(MixotypeLookAndFeel::getAppIcon())`（运行目录 `logo.png` 惰性加载，缺失不绘制） |
| 品牌字 | 图标右侧 8px（`--space-2`）起 **`Mixotype`**，等宽 14px **Bold**、**`--accent`** 主题色；其后 8px（`--space-2`）为窗口名（等宽 14px、`--text-secondary`，超宽截断） |
| 关闭按钮 | 最右侧，宽 = 标题栏高 × 1.2、占满标题栏高；常态透明 + X 图标 `--text-secondary`；悬停/按下 **`--state-error` 红底**（按下略深）+ X 白色；X 为按钮中心正方形框内 45° 对角线、1.5px 描边；**不随窗口激活态禁用**——插件 host 的编辑器是原生子窗口，持焦时 JUCE 会误判窗口失活，禁用按钮会吞掉 hover/点击（`ChromeWindow::activeWindowStatusChanged` 强制恢复） |
| 窗口边框 | 四周 1px `--border-default`（无原生标题栏时窗口无系统边框，自绘区分桌面） |
| 交互 | **拖动标题栏移动窗口**（JUCE `ComponentDragger` 内建）；可缩放窗口带右下角缩放手柄；双击标题栏无操作（无最大化按钮） |

实现分工：窗口行为在 `src/UI/Windows/ChromeWindow.h/cpp`（`DocumentWindow` 子类，非原生标题栏，纯 JUCE 无平台代码）；样式绘制在 `MixotypeLookAndFeel::drawDocumentWindowTitleBar` / `createDocumentWindowButton`（§9.2）。关闭回调经 `callAsync` 延迟执行——宿主可在回调中安全销毁窗口（插件窗口宿主正是这样清理的）。

---

## 6. Resize 与布局规则

### 6.1 全局窗口

| 属性 | 值 |
|------|-----|
| 最小尺寸 | 960×600px |
| 默认尺寸 | 1280×800px |
| 最大尺寸 | 4000×3000px |
| 缩放约束 | 无固定比例，自由拉伸 |

### 6.2 主界面区域划分

```
┌─────────────────────────────────────────────────────────────┐
│ Menu Bar (28px 固定高度)                                      │
├─────────────────────────────────────────────────────────────┤
│ Tool Bar (36px 固定高度：Time Sig | Snap | Follow)             │
├──────────────┬──────────────────────────────┬───────────────┤
│ Track Panel  │    Arrangement View          │ Plugin Browser│
│ (可拖拽宽度  │    (双向拉伸)                  │ (可拖拽宽度)  │
│  220px 默认) │                              │  300px 默认   │
│  160-400px   │                              │  180-500px    │
├──────────────┴──────────────────────────────┴───────────────┤
│ Mixer Panel (纵向可拖拽调整高度, 360px 默认 / 300-800px)       │
├─────────────────────────────────────────────────────────────┤
│ Transport Bar (固定高度 52px，播放控制组整体居中)               │
└─────────────────────────────────────────────────────────────┘
```

### 6.2b 无工程状态（欢迎页）

无工程时主界面只有菜单栏（28px）+ 欢迎页填满剩余区域：轨道列表、工具栏、编排视图、插件浏览器、混音台、走带栏全部隐藏；菜单中仅依赖工程的项（Close/Save/Import/Export/Undo/Redo/Zoom）禁用。经欢迎页"新建工程"/"打开工程"或菜单 File > New/Open 进入有工程状态后恢复 §6.2 布局；Close Project（Ctrl+W）回到本状态。视觉细则见 §8.7。

### 6.3 各面板缩放策略

| 面板 | 宽度 | 高度 | 缩放行为 |
|------|------|------|----------|
| **Menu Bar** | 拉伸填满 | 固定 28px | 宽度随窗口 |
| **Tool Bar** | 拉伸填满 | 固定 36px | 宽度随窗口 |
| **Track Panel** | 可拖拽 160-400px（默认 220） | 拉伸填满 | 右缘 3px 拖拽手柄（透明不可见，仅鼠标左右调整指针示意） |
| **Arrangement View** | 拉伸填满 | 拉伸填满 | 双向自适应 |
| **Plugin Browser** | 可拖拽 180-500px（默认 300） | 拉伸填满 | 左缘 3px 拖拽手柄（透明不可见，仅鼠标左右调整指针示意） |
| **Mixer Panel** | 拉伸填满 | 可拖拽 360 默认 / 300-800px | 上缘 6px 命中区拖拽（悬停顶部 3px accent-muted 条） |
| **Transport Bar** | 拉伸填满 | 固定 52px | 宽度随窗口 |

### 6.4 Track Panel 内部

- 面板头：30px（与标尺同高），"TRACKS" 等宽 14px SemiBold 次要色 + 底部 1px 分割线
- 行高与 Arrangement View 的 lane 高度对齐（动态 40-320px），垂直滚动同步（30Hz 轮询）
- 水平滚动固定不动（frozen column）
- 左缘轨道色条：可见 8px，点击区域 20px
- **行内三行式轨道头**（行高 ≥ 92px 时，行间距 8px；三行控件统一左对齐、起点色条区右 4px）：
  - 名称行 24px：轨道名 16px Bold（双击改名）
  - M/S 行 24px：M、S toggle 32×24px（§5.2 规格）左对齐、按钮间距 8px——与混音台同构、同源（操作与显示均绑定同一引擎 mute/solo，30Hz 投影同步，任一入口改动两边联动）
  - 组合行 24px：自动化下拉框通栏（24px 高，左对齐）+ 右侧 24×22px "+" 加号按钮（8px 右边距；点击弹自动化参数选择器，替代原 Add Automation 文字按钮）
- 行高 < 92px 时：退化为 68px 居中压缩块（上行 24px：名称 + 右侧加号按钮；下行 24px：下拉框通栏；M/S 省略——由混音台控制），防止重叠
- 行背景：`--bg-panel`；选中行 `--accent-muted` 填充；静音行黑 30% 压暗；行底 1px `--divider`

### 6.5 Arrangement View 内部

| 元素 | 宽度 | 高度 | 缩放行为 |
|------|------|------|----------|
| 标尺 | 拉伸填满 | 固定 30px | — |
| Lane 区域 | 拉伸填满 | 按 lane 高度 × 轨道数 | 垂直滚动 |
| 横向滚动条 | 拉伸填满（x 从 48+180 起，减去右条 28px） | 固定 14px | — |
| 纵向滚动条 | 固定 14px | 拉伸填满（y 从 34+100 起，减去底条 28px） | — |
| Zoom 横向滑块 | 固定 180px | 固定 28px | 左下角固定 |
| Height 纵向滑块 | 固定 28px | 固定 100px | 右上角固定 |
| "Zoom" 标签区 | 固定 48px | 28px | 左下角 |
| "Height" 标签区 | 28px | 固定 34px | 右上角（文字旋转 90°） |

Lane 高度范围 40-320px；缩放范围 50-200000 采样/像素。

### 6.6 Mixer Panel 内部

| 元素 | 宽度 | 高度 | 缩放行为 |
|------|------|------|----------|
| Track Strip | 固定 **94px**（110→94 -15%，§10 #41） | 拉伸填满 | 不拉伸，左侧排列，右侧留白 |
| Master Strip | 固定 94px | 拉伸填满 | 右侧固定 |
| Insert 区域 | 拉伸填满 | 可拖拽分配 | 上分割条 |
| Send 区域 | 拉伸填满 | 可拖拽分配 | 中分割条 |
| Fader 区域 | 拉伸填满 | 剩余空间（最小 130px） | 下方 |
| **电平表列** | 固定 **12px**（`--mixer-meter-w`） | 随推子区（"高度与推子相仿"） | **推子左侧**：距条左缘 10px（4px 区边距 + 6px `mixerMeterLeftGap`）后起 12px 列，与推子等高；不再有独立右侧电平表列，也不在推子背后 |
| Master POST 区域 | 拉伸填满 | 可拖拽分配 | **与普通通道 Send 区同位**：位于 Insert 区之下、M/S 之上，前后各一条分割条（insert 分割条在 pre/post 间互分；post 分割条在 post 与推子间互分） |
| **通道条间分隔线** | 1px | `--divider` | **相邻通道条之间**：条间 4px 空隙居中 1px 竖线（自条顶 24px 下至条底），空白区（轨道少、条未排满）不画 |

**Track Strip 内自上而下布局**（固定值）：

```
输出路由 ComboBox 24px（§5.3）
2px
"INSERT" 标签行 20px（标签 13px + 右侧 16px "+" 按钮）    ← insertLabelArea
2px
Insert 插槽列表（可变高度，插槽 26px/行距 28px，滚动条 8px）
分割条 4px
"SENDS" 标签行 20px（同 INSERT）
2px
Send 插槽列表（可变高度，默认最多显示 2 行）
分割条 4px
M/S 按钮行 28px（M、S 各占半宽，按钮 24px 高）
Pan 滑杆 22px
电平表列 12px | 推子（剩余空间，最小 130px；推子样式见 §8.2）
2px
名称区 20px（轨道色背景 + 白字 14px Bold）
```

**Master Strip 内自上而下布局**（与普通通道条统一风格：同面板底色、同插槽/按钮/推子样式；仅名称区为主题色 accent 标识；无输出路由与 Send 区——master 是混音终端。POST-FADER 区与普通通道的 Send 区同位、同为可拖拽分配高度）：

```
"INSERT" 标签行 20px（推子前效果链插槽，+ 按钮走同一插件浏览器）
2px
Insert 插槽列表（可变高度，滚动条 8px）
分割条 4px（insert 分割条：pre/post 互分）
"POST-FADER" 标签行 20px（推子后效果链插槽，+ 按钮）
2px
POST-FADER 插槽列表（可变高度，默认最多显示 2 行）
分割条 4px（post 分割条：post 与推子互分）
M/S 按钮行 28px
Pan 滑杆 22px
电平表列 12px | 推子（剩余空间，最小 130px）
2px
名称区 20px（accent 背景 + textOnAccent 白字 14px Bold，"Master" 不可改名）
```

- 高度预算分配：推子保底 → pan/mutes/标签/分割条固定 → insert/send 列表分剩余（send 默认 ≤2 行，insert 取余）；**普通条与 Master 条共用同一预算函数与面板级用户值**（`userInsertH`/`userFaderH`，`MixerPanel::computeStripHeightBudget`）——拖动任意一条的分割条，全部通道同步重排（Master 的 pre/post 列表分别扮演 insert/send 的角色）
- 分割条拖拽：insert 分割条在 insert/send 之间互分；send 分割条在 send 与推子之间互分；用户值存于面板级（`userInsertH`/`userFaderH`），strip 重建后保持
- Master 的 M/S/Pan/推子/插槽全部由 master 轨道（`Engine::masterTrackId` = -1，Group 型轨道）承载——与普通轨完全同构，30Hz 从引擎状态投影同步；POST-FADER 插槽操作推子后效果链（引擎图内位于 `TrackGainNode` 之后）

### 6.7 Plugin Browser 内部

| 元素 | 宽度 | 高度 | 缩放行为 |
|------|------|------|----------|
| 搜索框 | 拉伸填满（左右 8px 留白） | 32px | 顶部 |
| Tab 栏 | 拉伸填满（左右 8px 留白） | 28px | 搜索框下方，3 按钮等宽、间距 2px |
| TreeView | 拉伸填满 | 拉伸填满 | 垂直滚动 |

### 6.8 Tool Bar 内部（由传输栏第二行提升为独立工具栏；JUCE 标准工具栏体系，§10 #19）

**容器 + 模块模型**（§10 #19）：工具栏基于 JUCE `juce::Toolbar` 标准体系——模块经 `ToolBarFactory`（`juce::ToolbarItemFactory` 子类，`src/UI/Common/`）按 itemId 注册（`getAllToolbarItemIds`/`getDefaultItemSet`/`createItem`）；模块是 `ToolbarItemComponent` 子类（`isBeingUsedAsAButton = false`，模块整体不是按钮，内部控件各自交互）。模块的**拖拽重排 / 单独显示隐藏 / 恢复默认**经 JUCE 内置定制对话框提供（`Toolbar::showCustomisationDialog`，工具栏上右键触发）；布局持久化可经 `Toolbar::toString()`/`restoreFromString()`。

单行、左对齐，总高 36px（`toolBarHeight`），控件 24px 高、垂直居中（上下各 6px 边距）。模块总宽 = 内部控件宽 + 组间距 24px（`--space-6`）之和（JUCE Toolbar item 为无间距相邻布局）。

当前唯一模块——**时间轴设置**（`TimeAxisModule`，`src/UI/Common/TimeAxisModule.h/cpp`；30Hz Timer 轮询引擎拍号与 Follow 状态，控件是引擎状态的投影）：

- Time Sig：标签 70px + 分子下拉 40px + "/" 10px + 分母下拉 40px
- Snap：标签 40px + 下拉 84px
- Follow：图示按钮 `→|`（右向箭头 + 竖线，画布 11×12 填充），**24×24px 方形 toggle**（激活 `--accent`、`--text-on-accent`），悬停提示 "Follow Playhead"

新模块接入：在 `ToolBarFactory::ItemIds` 注册 ID → `createItem` 补分支 → 模块为 `ToolbarItemComponent` 子类（固定宽度经 `getToolbarItemSizes` 返回，内容布局在 `contentAreaChanged` 中实现）。

### 6.9 Transport Bar 内部

单行，总高 52px，播放控制组整体水平居中；组间距 24px（`--space-6`）、控件间距 8px（`--space-2`）：

- Play/Pause/Stop/Loop：**纯图形方形按钮 32×32px**（无文字；图标画布 10×12，按按钮高度 50% 等比缩放居中，Loop 环形箭头描边随缩放），Loop 为 toggle（激活 `--accent`）；悬停提示功能名
- BPM 组：标签 40px + BpmSpinBox 78px（§5.11，28px 高垂直居中）
- 位置显示：右侧 160px、等宽 18px Bold、右对齐、可双击编辑

走带栏视觉区分：底色 `transportBarColour`（`panelColour` 微亮 8%）+ 上下 1px `--border-default` 边框

---

## 7. 图标与矢量元素

所有图标使用 JUCE `Path` 自绘矢量图，**不引入外部位图资源**。

### 7.1 Transport 图标（`TransportBar::TransportButton`，绘制在 10×12 画布）

| 图标 | 描述 | Path 构造 |
|------|------|-----------|
| Play | 右向三角 ▶ | `addTriangle(0,0, 10,6, 0,12)`（填充） |
| Pause | 双竖线 ⏸ | `addRectangle(0,0,3,12)` + `addRectangle(7,0,3,12)`（填充） |
| Stop | 方块 ■ | `addRectangle(0,0,10,10)`（填充） |
| Loop | 环形箭头 ↻ | `addArc(1,1,10,10, -π/2, π)`（1.5px 描边）+ `addTriangle(1,4, 1,8, 4,6)`（填充，指向缺口） |

按钮为**纯图形方形按钮**（无文字，32×32px）；图标颜色跟随按钮状态（常态 `--text-primary`、激活 `--text-on-accent`）。

### 7.2 控件图标

| 图标 | 描述 | 说明 |
|------|------|------|
| Chevron Down | 下拉箭头 ▾ | 6×4px，1.5px 描边，`--text-secondary`（ComboBox 右侧 10px 区；BpmSpinBox 上下箭头同构，见 §5.11） |
| Follow | 播放头跟随 →\| | 右向箭头 + 竖线（画布 11×12 填充），关闭 `--text-secondary` / 开启 `--text-on-accent`（ToolBar 方形 toggle 按钮） |
| Plus | 添加 + | 等宽 14px 文字，`--text-secondary`；悬停 `--bg-hover` 底 + `--text-primary`（混音台区域 "+" 16×16px） |
| Bypass | 旁路开关 | 6px LED 圆点（插槽内，§5.9）：绿 `--state-success` = 启用、灰 `--text-tertiary` = 旁路 |

### 7.3 文字型图标

M（静音）、S（独奏）、Add Automation 均为文字按钮，无位图。

### 7.4 产品图标（位图资源，非 Path 矢量）

产品图标为**自产位图资源** `src/Assets/logo.png`（1024×1024、深色底方图：M 标识 + "Mixotype" 字标 + 副标语），不满足本节"Path 自绘"约定，属唯一例外。**双通道分发**：

- **exe 平台图标**：CMake `juce_add_gui_app` 的 `ICON_BIG` 在**配置期**从该 PNG 生成平台图标——Windows `icon.ico` 嵌入 exe（任务栏/原生标题栏/资源管理器自动显示）、macOS `.icns`、iOS xcassets；跨平台构建无需额外素材。
- **UI 绘制副本**：构建时 `POST_BUILD` 拷贝到运行目录（与字体同模式，§3.1），`MixotypeLookAndFeel::getAppIcon()` 惰性读取并缓存，缺失时跳过绘制并记日志。用于 ChromeWindow 标题栏（§5.13）与欢迎页（§8.7）。**绘制用预缩放缓存变体 `getAppIcon(size)`**：按目标边长渐进式减半缩放（每步面积平均、无混叠）后高质量（bicubic）收尾，按尺寸缓存；绘制为 1:1 blit，避免渲染器对 1024px 原图做单次大幅缩小产生的锯齿（差异记录 #34）。

---

## 8. 面板级视觉细则

### 8.1 编排视图内容绘制

| 元素 | 规范 |
|------|------|
| 背景 | `--bg-base`；隔行 lane 白色 1.5% 微亮条（奇数 lane）；lane 底 1px `--divider` |
| 静音 lane | 黑 30% 压暗 |
| 自动化编辑态 | 选中参数时 lane 黑 35% 压暗（音频块变暗，包络线成为视觉焦点） |
| 片段 | 上下各缩进 8px、2px 圆角、填充 `colors.waveform` 90%（轨道色派生）、边框白色 8%；选中态 2px `--accent` 边框 |
| 加载中片段（骨架） | 同片段样式（填充色块，**不绘波形**）；中心绘制**旋转弧形加载图标**（白色 85%、2px、250° 弧、18px 直径，随 30Hz 重绘旋转）。异步导入完成的瞬间换入真实数据与波形（差异记录 #37） |
| 波形 | 逐列竖线、纯白（不透明度 55%→80%→100%，§10 #40/#41） |
| 标尺 | 面板底；小节数字等宽 14px 次要色 + 底部 12px `--text-tertiary` 刻度线；拍线 6px `--border-subtle`；时间刻度（秒）同样式 |
| 标尺循环区 | 顶部 4px `--accent` 60% 条 + 两端 1px `--accent` 边界线 |
| Lane 循环区 | `--accent` 6% 填充 + 50% 边界线 |
| 播放头 | **1px `--state-error`** + 顶部 9×8 三角帽（状态红，非主题色） |
| 自动化包络线 | `--accent` 80%、1.5px；**Y 轴为 dB 对数刻度**（与推子同一映射，`GainConversions.h`）：曲线值 0.5 = 0 dB 落在 lane 可用区 3/4 处，1.0 = +6 dB 顶端，0.0 = 静音底端；越靠 0 dB 越精细 |
| 自动化点 | 6px 圆形、`--accent` 填充 + 1px `--text-primary` 描边；悬停 8px、`--accent-hover` |
| 自动化基线（无点时） | `--accent` 35% 虚线（4-4 间距），位于 **0 dB 线**（可用区 3/4 处） |
| 拖放预览 | 每个被拖文件一个**半透明骨架**（同片段几何：轨道色 45% 填充 + 白色虚线描边 + 顶部文件名标签），位置 = 实际落点（时间 = 鼠标 x 吸附后的网格点，轨道 = 鼠标 y 所在轨道及按序顺延的分轨）——**随鼠标实时移动**；落点超出轨道数时以 `--accent` 色显示在**将新建轨道**的位置；拖到编组轨上显示红色拒绝框（`--state-error` 18% 填充 + 1px 边框）。预览与实际导入共用同一落点解析（差异记录 #38） |
| 底部缩放条 | `--bg-panel` + 顶 1px `--divider`；"Zoom" 等宽 12px 次要色 |
| 右侧高度条 | `--bg-panel` + 左 1px `--divider`；"Height" 旋转 90° 等宽 12px 次要色 |

### 8.2 混音台视觉

| 元素 | 规范 |
|------|------|
| 面板头 | 24px，"MIXER" 等宽 12px SemiBold 次要色 + 底部 1px `--divider` |
| 名称区 | **条底部 20px**（轨道色背景，静音用 muted 变体）、白字 14px Bold |
| 分割条 | 4px `--bg-hover`；悬停 `--accent-muted` 35% |
| 峰值表 | **推子左侧 12px 列**（1px 圆角、`--bg-surface` 底，高度随推子区）；**dB 对数刻度**（`peakToMeterLevel`，`GainConversions.h`）：0 dBFS = 条顶、-60 dBFS = 条底，**常用区段 0~-30 dBFS 占顶部 75%**，**顶部 20% 覆盖 0~-12 dBFS**（参考点 -6/-12/-30 dBFS 位于 0.90/0.80/0.25）——大响度素材的窗口 RMS 电平（一般低于峰值 8~10 dB）仍能进入顶部区；**检测为窗口 RMS**（`LevelDetector.h`：逐 block RMS + **20ms** 单极点平滑，接入 `TrackGainNode` 与 master 总线计量）——响应灵敏又无逐 block 抖动（差异记录 #39）；填充三色带按 dBFS 参考点：绿 < -12 dBFS、黄 -12~-6 dBFS、红 ≥ -6 dBFS（红带在顶端，红/黄带各占 10%） |
| 音量推子 | 轨道为**细白线**：2px 宽、纯白 90%（`--text` 白线）、居中于推子列；**滑动时不对轨道着色**（无 accent 填充，拇指位置即值）；**拇指 20×14**（宽/低，真实推子比例）、`--text` 填充、3px 圆角；**行程为 dB 对数刻度**（滑杆内部 0..1 归一化，`gainToNormalized`/`normalizedToGain` 双向转换，二者精确互逆）：+6 dB = 顶端、**0 dB 线在行程 3/4 处（顶端下 1/4）**、底端 = -∞ 静音；四段各 25% 行程（+6~0 / 0~-12 / -12~-24 / -24~-70 dB），零线附近最精细 |
| Master Strip | 与普通通道条统一：面板色底 + **底部 20px `--accent` 条** + textOnAccent 白字；含 INSERT/POST-FADER 插槽区（POST 与 Send 同位、可拖拽分割条）、M/S、Pan、左侧电平表列 + 推子 |

### 8.3 轨道列表视觉

| 元素 | 规范 |
|------|------|
| 行背景 | `--bg-panel`；选中 `--accent-muted` 填充；静音黑 30%；行底 1px `--divider` |
| 色条 | 8px 可见、20px 点击区（点击弹 ColorPicker，28×28 色块 4 列网格） |

### 8.4 音频设置弹窗（AudioSettingsPanel）

| 元素 | 规范 |
|------|------|
| 窗口 | **自定义风格窗体 ChromeWindow**（§5.13）标题 "Audio Settings"、640×520、可调整大小（无右下角缩放手柄） |
| 面板内边距 | 20px（`--space-5`） |
| 状态栏 | `--bg-surface` 底、3px 圆角（标签外扩 8×4px）、等宽 14px Bold；内容：采样率/缓冲/输出延迟/输入延迟 |
| 设备选择 | JUCE `AudioDeviceSelectorComponent`（内嵌，样式随全局 LAF） |

> 未 1:1 复刻原型的表单行（该组件自带完整设备管理逻辑，保持原生组件避免破坏功能）。

### 8.5 其他弹窗/浮层

| 元素 | 规范 |
|------|------|
| 自动化参数选择器 | TreeView 面板底；复选框 14×14 3px 圆角（启用 `--accent`/未启用 `--bg-surface` + `--border-default` 边框）；参数名等宽 13px；分组标题等宽 12px SemiBold 次要色 |
| 删除自动化曲线窗口 | 320×520、等宽 14px 列表（行高 24px）、选中行 `--accent` 30% |
| 工具提示 | `--bg-elevated` 底 + `--border-default` 描边 |
| 插件浮动窗口（PluginWindow） | **自定义风格窗体 ChromeWindow**（§5.13）：标题栏品牌字后显示插件名，可缩放（右下角手柄）；内容 = 插件 editor（resizeToFit，尺寸跟随插件 UI） |
| 启动开屏页（StartupWindow） | 560×340、原生标题栏；控制台文本区等宽 15px、独立深底 `#101018`、无边框；逐行输出启动序列日志 |
| 新建工程对话框（NewProjectDialog） | **自定义风格窗体 ChromeWindow**（§5.13）不可缩放 480×330；表单行 = 标签 110px（等宽 14px 次要色）+ 控件；工程名 TextEditor（§5.8）；位置 Label（surface 底）+ "Browse..." 按钮（目录 FileChooser）；采样率 ComboBox（44.1/48/88.2/96 kHz，预选当前设备率）；位深 ComboBox（16/24/32，默认 24）；拷贝策略 CheckBox（§5.2b "Copy imported audio into the project folder"，默认勾选）；底部 "Cancel" / "Create Project"（accent 选中态） |
| 导出对话框（ExportDialog） | **自定义风格窗体 ChromeWindow**（§5.13）不可缩放 500×320；输出文件 TextEditor + "Browse..."（*.wav 保存）；范围 ComboBox（Whole Project / Loop Region，无循环时禁用）；位深 ComboBox（默认工程位深）；采样率 ComboBox（首项 "Project (N Hz)" + 44.1/48/88.2/96 kHz，默认跟随工程）；底部 "Cancel" / "Export"。默认路径 `<工程目录>/Export/<工程名>.wav`（未保存工程 = 用户主目录） |

### 8.6 轨道色派生（TrackColor）

轨道主色由用户选择（`ColorPicker` 预设 28×28 色块、4 列网格），其余颜色（波形、轨道背景、表头、推子强调、静音变体）由 `Utils/TrackColor.cpp` 从主色派生，用于：轨道列表色条、混音台名称区、编排视图片段填充。

### 8.7 欢迎页（WelcomePage，无工程状态）

无工程状态的主界面内容（`src/UI/Windows/WelcomePage.h/cpp`，占满菜单栏以下区域）。布局：**左上角**为产品图标 + 大标题问候语同行；**按钮两行堆叠、水平居中**于标题行下方剩余空间（垂直居中）：

| 元素 | 规格 |
|------|------|
| 背景 | `--bg-base` 全区域 |
| 产品图标 | 左上角，**105×105**（= 欢迎语字号 ×2.625），`stretchToFit` 绘制 `logo.png`（1024×1024 深底方图，自带背景色，见 §7.4）；距页边 32px（`--space-8`）。原虚线占位框已移除（差异记录 #31）；尺寸经用户反馈迭代（差异记录 #32） |
| 问候语 | **大标题字号 40px Bold（`--text-title`）`--text-primary`**，位于图标右侧 32px（`--space-8`，经用户反馈由 8px 扩大 4 倍，差异记录 #32）、**在图标行高内垂直居中**（字号小于图标高度，见 #30），如 "Good afternoon, \<full user name\>"（`juce::SystemStats::getFullUserName`）；按本地时间三档英文问候：5-12 点 "Good morning" / 12-18 点 "Good afternoon" / 其余 "Good evening" |
| 新建工程按钮 | 160×36px 等宽 15px；**accent 主按钮**——`setToggleState(true)` + `setClickingTogglesState(false)` 常驻开启态（accent 底 + 白字，同插件浏览器激活 Tab 手法）；文字 "New Project" |
| 打开工程按钮 | 160×36px 等宽 15px；常态按钮（`--bg-surface` 底 + `--border-default` 边框 + `--text-primary` 字）；文字 "Open Project" |
| 按钮布局 | 两行堆叠、水平居中，行距 12px（`--space-3`）；整列在标题行下方（32px 间隔）剩余空间的垂直中部 |

欢迎页全部文字为英文（与产品定位一致——AI 与开发者友好）。进入/退出：`MainContent::updateLayoutForProjectState` 依据 `ProjectManager::isProjectOpen()` 整体切换面板可见性；无工程时窗口标题仅 "Mixotype"（无工程名/脏标记）。实现位置 `src/UI/Windows/WelcomePage.{h,cpp}`。

---

## 9. 代码实现映射

### 9.1 样式唯一来源：MixotypeLookAndFeel

**所有颜色、字体、间距、圆角、布局尺寸 token 集中在 `MixotypeLookAndFeel`（`src/UI/MixotypeLookAndFeel.h/cpp`）；组件内禁止硬编码样式**（颜色一律引用 LAF 常量，禁止魔法数值）。各常量名见 §2-§6 各表。

### 9.2 LookAndFeel 覆盖方法清单

```cpp
// 控件绘制（§5）
void drawButtonBackground(...)          // TextButton 四状态 + 边框
void drawToggleButton(...)              // 开关：功能色按文字分派（M/S/B/其他）
void drawComboBox(...)                  // 下拉框 + 右侧窄箭头
void positionComboBoxText(...)          // 文字让开箭头区
juce::Font getComboBoxFont(...)         // 等宽 14px
void drawLinearSlider(...)              // 推子/横向滑杆（4px 轨道 + accent 填充 + 12px 滑块）
void drawRotarySlider(...)              // 旋钮
bool areScrollbarButtonsVisible()       // false（无箭头按钮）
int getMinimumScrollbarThumbSize(...)   // 4px
void drawScrollbar(...)                 // 滑槽/滑块透明度状态

// 菜单栏（§5.10）
void drawMenuBarBackground(...)         // 面板底 + 底部 1px 分割线
void drawMenuBarItem(...)               // 悬停/展开状态
int getDefaultMenuBarHeight()           // 28
int getMenuBarItemWidth(...)            // 文字宽 + 24
juce::Font getMenuBarFont(...)          // 等宽 15px

// 工具栏（§6.8）
void paintToolbarBackground(...)        // 面板底 + 底部 1px 分割线（与菜单栏同构）
void paintToolbarButtonBackground(...)  // 空实现——模块整体非按钮（isBeingUsedAsAButton=false），控件各自绘制状态背景

// 字体（§3）
juce::Font getTextButtonFont(...)       // 按文字分派 13/14/15px
juce::Font getPopupMenuFont()           // 等宽 15px

// 自定义窗体标题栏（§5.13）
void drawDocumentWindowTitleBar(...)    // 面板底 + 底部 1px 分割线 + 产品图标（setIcon 传入）+ 主题色 "Mixotype" + 窗口名
juce::Button* createDocumentWindowButton(...) // 关闭按钮（ChromeCloseButton：方形悬停高亮 + X 图标）
```

### 9.3 字体资源与编译

分发方式、加载逻辑与缺失回退见 §3.1；构建侧仅需一条 `POST_BUILD` 复制命令（CMakeLists.txt 现状，字体 + 产品图标一起拷）：

```cmake
add_custom_command(TARGET Mixotype POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ThirdParty/Fonts/MiSans-Regular.ttf
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ThirdParty/Fonts/MiSans-Bold.ttf
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Assets/logo.png
        $<TARGET_FILE_DIR:Mixotype>)
```

- 构建：Mixotype 目标启用 MSVC `/utf-8`（中文注释安全，勿移除）
- 渲染：LAF 构造时 `Font::setDefaultMinimumHorizontalScaleFactor(1.0f)`（禁止水平压缩，§3.3）

### 9.4 主题换肤

修改 `MixotypeLookAndFeel::accentColour` 一处；`accentHover()`/`accentMuted()`/`textOnAccent()` 自动跟随。

### 9.5 新增/修改 UI 的检查清单

- [ ] 颜色/间距/字号引用 LAF 常量，无魔法数值
- [ ] 控件状态（常态/悬停/按下/选中）符合 §2.6
- [ ] 布局尺寸遵循 §6（含栅格 4px 倍数）
- [ ] 长文本不压缩、截断显示（§3.3）
- [ ] 中文文本渲染正常（内嵌字体覆盖）
- [ ] 高 DPI 下比例一致（相对布局而非固定像素堆叠）
- [ ] 引擎状态同步（控件是引擎状态的投影，见 Agents.md §2.4）

---

## 10. 与早期设计文档的差异记录

实现与早期设计文档（`design-language.md` / `design-notes.md`，已并入本文档）不一致处的决策与原因（实现与早期设计冲突时以本文档为准）：

| # | 条目 | 原始文档 | 实现（v1.1） | 原因 |
|---|------|---------|-------------|------|
| 1 | **字体族** | 系统字体栈（Consolas/Cascadia/JetBrains + 中文回退 Microsoft YaHei） | **MiSans（免费商用）**，全 UI 单一字体 | MiSans 专为屏幕 UI 设计、中文西文均清晰、数字等宽（tabular）保数值对齐；随应用便携分发（运行目录资源文件，见 #15） |
| 2 | **轨道条宽度** | 90px 固定 | **110px 固定** | 90px 偏窄、插槽文字局促 |
| 3 | **文本压缩** | 未提及（JUCE 默认 0.7 水平压缩） | **全局禁止压缩（1.0）**，超宽截断 | JUCE drawFittedText 的水平缩放会把超宽文本压窄；规范强制 1.0 |
| 4 | TextEditor 背景 | `--bg-elevated` | `--bg-surface` | 实现取 surface（与全局控件底一致） |
| 5 | 播放头颜色 | 未定义 | `--state-error` 红 + 三角帽 | 原型 `.playhead` 明确为状态红 |
| 6 | 轨道行背景 | 未明确（原型为面板底 + 色条 + 选中 accent-muted） | 面板底 + 色条 + accent-muted 选中 + 静音压暗 | 原型决定（原实现用轨道色整行背景） |
| 7 | Lane 底色 | 未明确（原实现用轨道色） | `--bg-base` + 隔行 1.5% 微亮条；轨道色由片段承载 | 原型 `.lane`/`.lane-alternate` |
| 8 | 混音台默认高度 | 400px | **360px** | 原型 `.mixer-panel height: 360px` |
| 9 | 自动化点样式 | 方形 5px | **6px 圆形 accent + 白描边，悬停放大** | 原型 `.automation-point` |
| 10 | 标尺刻度 | 全高 1px 线 | **底部短刻度**（小节 12px / 拍 6px）+ 数字 | 原型 `.ruler-mark` |
| 11 | 峰值表 | 5px 宽 accent 单色 | **7px 宽绿黄红渐变** | 原型 `.peak-meter` 渐变 |
| 12 | 标尺高度 | 26px | **30px**；滚动条 12→14px；缩放条 24→28px | 规范 §6.5 常量（`--ruler-h` 等） |
| 13 | 音频设置弹窗 | 原型含自定义标题栏/表单行 | 保持 JUCE `AudioDeviceSelectorComponent` 内嵌 + 状态栏 | 避免破坏设备管理逻辑（业务红线） |
| 14 | **全局字号** | 11/12/13/14/16/18px 六档 | **整体 +2px**（13/14/15/16/18/20px） | 原字号偏小；布局联动：轨道列表 200→220px、Add Automation 按钮 120→140px、Bypass 按钮 16×16→20×20、列表/树行高 22→24px、混音台名称区 22→26px、标签行 22→24px、Master 名称区 20→24px、传输栏 BPM 文本框 50→58px（组宽 104→112）、Time Sig 标签 58→70px、Snap 标签 34→40px、片段标签区 14→16px、压缩块 60→68px；菜单栏/标尺/插槽 26px 等固定高度经核算可容纳，未动 |
| 15 | **字体分发方式** | 嵌入 exe（`juce_add_binary_data`） | **运行目录资源文件**（构建时 `POST_BUILD` 复制到 exe 目录，运行时从 exe 目录读取） | 字体作为资源文件随程序分发，exe 体积减小（93→32MB）；文件缺失时回退系统字体（`getUiTypeface` 返回空 + 日志）。发布时字体文件必须与 exe 同目录 |
| 16 | **时间轴设置条提升为工具栏** | 走带栏两行（56px）：Row 2 为 Time Sig/Snap/Follow | **独立 ToolBar（36px）**：位于菜单栏之下、编排视图之上，时间轴设置是其中的一个模块；走带栏改为单行 52px、播放控制组整体居中 | 时间轴设置提升为工具栏模块（为后续模块预留位置）；两栏均加高保证控件上下边距（工具栏控件 24px 高、走带栏按钮 32px）；走带栏底色 `transportBarColour`（面板色微亮 8%）+ 上下 1px 边框与主区域区分 |
| 17 | **走带栏按钮与 BPM 控件** | 文字按钮（Play/Pause/Stop/Loop 图标+文字）+ IncDecButtons 滑杆（裸文本 58px + 两个 +/- 方形按钮）+ Follow 文字 toggle | **纯图形方形按钮 32×32**（图标 50% 等比居中）+ **BpmSpinBox 合并控件**（整体框体：64px 文本编辑区 + 右缘 14px 上下箭头列，28px 高垂直居中）+ Follow 图示 `→|` 方形 toggle（24×24） | 播放按钮纯图形 1:1；Follow 图示化；58px 文本框装不下 18px 等宽数字（省略号）、独立 +/- 按钮与编辑框割裂——合并为单个框体控件；"BPM" 标签 34→40px（同样截断） |
| 18 | **独立窗体外观** | 插件浮动窗口/音频设置弹窗用**原生标题栏** | **自定义风格窗体 ChromeWindow**（§5.13）：非原生标题栏 DocumentWindow——26px 细标题栏，左侧主题色加粗 "Mixotype" 品牌字 + 窗口名（次要色），最右侧方形关闭按钮（**悬停红色高亮** + 正方形框内 45° X），拖动标题栏移动窗口，四周 1px 边框；纯 JUCE 实现（`ComponentDragger` 拖动 + LAF 绘制），**无平台代码** | 独立窗体品牌化统一外观（主题色标识 + 风格化关闭按钮），摆脱系统标题栏样式；绘制集中在 `MixotypeLookAndFeel::drawDocumentWindowTitleBar`/`createDocumentWindowButton`（§9.2），随主题色联动；关闭回调 `callAsync` 延迟，宿主可安全销毁窗口。实现细节：X 用 reduced() 统一缩进会被压扁，须用正方形框内对角线；悬停用红色（关闭=危险操作，`--state-error`），不用 `--bg-hover`；关闭按钮不随窗口激活态禁用（插件原生子窗口持焦时 JUCE 误判失活） |
| 19 | **工具栏实现方式** | 自研 `ToolBar` 组件（`UI/Transport/ToolBar.h/cpp`，时间轴设置硬编码在构造函数中） | **JUCE 标准工具栏体系**：`juce::Toolbar` + 项目侧 `ToolBarFactory`（`ToolbarItemFactory` 子类，模块注册表）承载全部模块；时间轴设置独立为 `TimeAxisModule`（`ToolbarItemComponent` 子类，§6.8）；模块的拖拽重排/单独显示隐藏/恢复默认经 JUCE 内置定制对话框（工具栏右键触发）；工具栏基础设施移至 `UI/Common/` 公用控件目录 | 工具栏须与工业软件一致（按功能模块划分、可拖动、可单独隐藏/显示），时间轴设置只是其中可加载的一个模块；JUCE `Toolbar`+`ToolbarItemFactory`+`ToolbarItemPalette` 原生具备全部所需行为（编辑模式拖拽、palette 上/下模块、`toString`/`restoreFromString` 持久化），自研属于重复造轮子。视觉保持：36px 面板底色 + 底部 1px 分割线（`paintToolbarBackground` 覆盖，§9.2）；`getToolbarItemSizes` 返回固定模块宽（内部控件宽 + 组间距之和），`contentAreaChanged` 中布局子控件 |
| 20 | **轨道列表宽度** | 固定 220px | **可拖拽 160-400px（默认 220，右缘 3px 拖拽手柄）** | 轨道头三行式布局（见 #21）需要宽度自由度；拖拽条与插件浏览器同构——`MainContent::PanelResizeBar` 泛化为回调配置（`setTarget` 注入面板宽度 get/set + 拖拽方向），主界面两条 resize bar（轨道列表、插件浏览器）复用同一类 |
| 23 | **侧面板拖拽手柄** | 6px 宽，悬停 accent-muted 高亮条 | **3px 宽，完全透明（不绘制任何内容，鼠标 `LeftRightResize` 指针为唯一提示）** | 用户反馈：6px 过粗、悬停高亮多余；面板间分隔已由两侧面板自身边界（1px divider）表达，手柄不再自绘 |
| 21 | **轨道头布局** | 两行式（上行：色条 + 轨道名 + Add Automation 文字按钮 140px；下行：自动化下拉框通栏），行高 <64px 退化 68px 压缩块；色条可见 4px | **三行式**（名称行 24px → 8px 间距 → M/S 行 24px（32×24 toggle，§5.2）→ 8px 间距 → 下拉框 + 24px "+" 加号按钮行 24px，三行左对齐），行高 <92px 退化压缩块（名称 + 加号 + 下拉框，M/S 省略）；**色条 4→8px 可见** | 用户需求：轨道头承载 M/S 控制（与混音台按钮同构同源——同一引擎 mute/solo，30Hz 投影同步，Agents.md §2.4 约束）；加号按钮（§7.2 Plus 语义）代替 Add Automation 文字按钮，为 M/S 行腾出空间；按用户反馈调整：行间距 0→8px、M/S 由半宽瘦长改 32×24（与混音台一致）、三行左对齐 |
| 22 | **混音台名称区** | 26px 高、白字 15px Bold（Master 24px） | **20px 高、白字 14px Bold**（Master 同步 20px） | 用户需求：名称区降低 25%（26×0.75=19.5 → 4px 栅格取 20px，§4.1），字号同步下调一档 15→14px，紧凑感与轨道头名称行呼应 |
| 24 | **电平表与推子** | 独立 7px 右侧电平表列 + 底部标准推子 | 初版融合：电平表宽条（≤36px）绘制在推子区域背后，推子滑杆叠加其上 | 用户需求：电平表与音量推子融合、推子直接在电平表上滑动；分离的 7px 表列与推子割裂且占用条宽。**经用户反馈改为 #26 布局**（推子左侧 12px 列），本条为中间态记录 |
| 25 | **Master 通道条** | 仅名称 + 主音量推子（无插槽/M/S/Pan） | **与普通通道条统一**：INSERT（推子前）+ POST-FADER（推子后）双效果链插槽区、M/S、Pan、推子；仅名称区 accent、无输出路由/Send 区 | 用户需求：Master 与普通通道条样式统一，补齐 insert/推子后效果链/M/S/Pan；引擎侧 master 总线升级为 Track（id -1，Group 型）——全部既有轨道基础设施（插件链/撤销/自动化/序列化）免费复用，POST-FADER 插槽操作引擎新增的推子后插件链（图内位于 `TrackGainNode` 之后）。POST-FADER 区位置初版置于推子下方，**经用户反馈移至与 Send 区同位**（#26） |
| 26 | **推子-电平表布局与推子样式**（用户反馈迭代） | 初版融合：电平表在推子背后；推子轨道 4px 暗色、有 accent 着色；拇指 12×12 | **电平表移到推子左侧**（12px 固定列、高度随推子区）；**推子轨道收窄为 2px 细白线**（纯白 90%，`FaderMeterLookAndFeel` 只画轨道线 + 拇指，无背景）；**滑动时不对轨道着色**（移除 accent 填充）；**拇指加大为 20×14**（宽/低，真实推子比例）；**Master 的 POST-FADER 区移到与 Send 同位**（Insert 区之下、M/S 之上），与普通条共用 `computeStripHeightBudget` + 面板级分割条状态（`userInsertH`/`userFaderH`），两条分割条（pre/post 互分、post/推子互分）可拖拽调整 | 用户反馈：1) 电平表放推子左侧、高度与推子相仿；2) 推子轨道收窄加亮为细白线、滑动不着色、滑块加大成真实推子比例；3) POST-FADER 位置应在 Send 同位并支持拖拽调整高度。token：`faderLineWidth`/`faderThumbWidth`/`faderThumbHeight`/`mixerMeterWidth`（§9）；SplitterBar 泛化为回调构造，拖拽状态提升至面板级 |
| 27 | **电平/增益 dB 对数刻度** | 电平表/推子/音量自动化全为线性刻度：电平 `height×level`、推子范围 0–2 线性、自动化 Y 轴线性 | **全部改为 dB 对数刻度**（新增 `src/Utils/GainConversions.h` 统一转换）：**峰值表**——0 dBFS=条顶、-60 dBFS=条底、四段渐密（-6/-12/-24 dBFS 参考点：顶部 20% 只含 6 dB、底部 36% 含 36 dB），波段按 dBFS 参考点（绿<-12 / 黄 -12~-6 / 红≥-6，红带在顶端）；**推子**——内部 0..1 归一化 + `gainToNormalized`/`normalizedToGain` 双向转换（**精确互逆**，30Hz 同步回写往返无漂移），+6 dB=顶端、**0 dB 线在行程 3/4 处**、底端 -∞，四段各 25% 行程（+6~0 / 0~-12 / -12~-24 / -24~-70 dB）零线附近最精细；**自动化包络线**——Y 轴同推子映射，曲线值 0.5=0 dB（播放应用 `×2` 展开到线性 0..2），默认虚线基线即 0 dB 线 | 用户需求：主流 DAW 的电平表 0 刻线在顶端、底端 -∞、越靠上越精细；推子零刻线在顶端约 1/3 处、+6 dB 冗余、底端 -∞（**经用户反馈改为行程 3/4 处**）；编排视图音量自动化同理、默认起点为零刻线。内部数据模型（`Track::volume` 线性 0..2）保持不变，转换仅发生在 UI 渲染层与自动化播放应用处，RPC/撤销/序列化不受影响。**语义变更**：`automation.*` 的 volume 曲线值 0.5 原为 -6 dB、现为 0 dB（ControlApi.md §6.7 已同步）。实现教训：`gainToNormalized` 中段公式初版符号错误导致与 `normalizedToGain` 不互逆（0.5↔0.417），30Hz 同步回写使拖动的推子拇指每 tick 跳回错误位置（"推子鬼影"）；互逆性需数值验证（v → gain → v' 往返） |
| 28 | **新建/导出对话框** | 早期设计未定义（File 菜单功能为占位） | **新增 `NewProjectDialog`/`ExportDialog`**（ChromeWindow 风格，§8.5）：新建询问工程名/位置/采样率/位深/拷贝策略并**立即创建工程目录 + 保存空工程**；导出提供范围（全工程/循环区）/位深（16/24/32）/采样率选项，默认输出 `<工程目录>/Export/` | 工程管理闭环需求：新建不再直接清空（主流 DAW 向导式），导出补齐选项（对标 PT/Cubase）。工程目录结构（`Audio/` 原件副本 + `Cache/` SRC 缓存）与采样率自动切换见 Architecture.md §4.11 |
| 29 | **应用启动状态** | 启动即进入一个隐式 "Untitled" 空工程；Close Project = 重置为新的空工程 | **启动进入无工程状态（欢迎页 §8.7）**；Close Project（Ctrl+W）关闭工程回到欢迎页；新建/打开工程才进入有工程状态 | 用户需求：程序应有"有工程/无工程"两种明确状态。实现：`ProjectManager::isProjectOpen()`/`closeProject()`（closeProject 清理引擎与元数据但不建新工程、不切设备率）；`MainContent::updateLayoutForProjectState` 整体切换面板可见性；无工程时窗口标题仅 "Mixotype"、依赖工程的菜单项与快捷键禁用（New/Open 两态可用） |
| 30 | **欢迎页布局与文案** | 初版（#29 同批）：图标占位 120×120 居中 + 中文五档问候语（早上/上午/中午/下午/晚上）16px 居中 + 按钮并排一行居中 | **左上角 70×70 图标占位 + 28px Bold 大标题问候语同行**；按钮分两行堆叠、水平居中于下方剩余空间；**全部文字英文**（"Good morning/afternoon/evening, \<用户名\>" 三档 + "New Project"/"Open Project"） | 用户反馈：1) logo 应在左上角、问候语用大标题字号且与 logo 同高；2) 新建/打开工程按钮分两行、横向居中；3) 欢迎页文字全部英文；4) 28px logo 偏小——**长宽 ×2.5 为 70px**（欢迎语字号保持 28px 不变，改为在图标行高内垂直居中）。新增字号档 `fontTitle`（28px，§3.2 七档） |
| 32 | **欢迎页图标放大与间距**（用户反馈迭代） | 70×70 图标 + 与问候语间距 8px（`--space-2`） | **图标边长 +50% → 105×105**；**与问候语间距 ×4 → 32px（`--space-8`）**。问候语仍 28px、在图标行高内垂直居中；按钮列随图标底部自然下移（`computeLayout` 自适应） | 用户反馈：欢迎页图标偏小；与标语间距过近。token 复用 `space8`，无新增常量 |
| 33 | **欢迎语字号加大**（用户反馈迭代） | `fontTitle` 28px | **40px**（全局字号档位同步调整：13/14/15/16/18/20/**40**px） | 用户反馈：欢迎语字号太小，要求效果明显。图标保持 105px 不变（= 40px 字号 ×2.625）；问候语在图标行高（105px）内垂直居中。`fontTitle` 仅欢迎页使用，无其他影响 |
| 34 | **图标绘制防锯齿（预缩放缓存）**（用户反馈迭代） | `getAppIcon()` 返回 1024×1024 原图，欢迎页/标题栏经渲染器 `drawImageWithin` 单次缩到 105/18px 绘制（默认 medium 插值）——大幅缩小锯齿明显 | **新增 `getAppIcon(int size)`**：渐进式减半缩放（每步面积平均 box 滤波，与 CMake 构建期 ico 生成器 `rescaleImageForIcon` 同款）后 high（bicubic）最终收尾，按尺寸缓存于 `MixotypeLookAndFeel` 静态 map；绘制点改为 1:1 blit 预缩放图，无二次插值。消息线程独占缓存，无需锁 | 用户反馈：图标在欢迎页（105px）与 ChromeWindow 标题栏（18px）锯齿非常明显。附赠收益：paint 变为 1:1 拷贝，比每次重采样更快。平台图标（ico）由构建期生成器生成，本就渐进式缩放，不受影响 |
| 31 | **软件图标落地（logo.png）** | 欢迎页为 70×70 虚线占位框 + "M" 字（#30）；ChromeWindow 标题栏无图标（纯文字品牌字）；exe 无平台图标 | **产品图标 `src/Assets/logo.png`（1024×1024 深底方图）**：① exe 平台图标（任务栏/原生标题栏/资源管理器）经 CMake `ICON_BIG` 在**配置期**生成嵌入（Windows `icon.ico`、macOS `.icns`、iOS xcassets）——一次素材跨平台生效；② UI 绘制副本以**运行目录文件**分发（与字体同模式，构建时 POST_BUILD 拷贝），`MixotypeLookAndFeel::getAppIcon()` 惰性读取、缺失跳过绘制并记日志；③ 欢迎页虚线占位框**移除**、改绘真实图标（§8.7 产品图标行）；④ ChromeWindow 标题栏品牌字前新增 18px 产品图标（§5.13） | 用户提供正式图标设计并希望作为程序图标；**否决二进制数据嵌入**（`juce_add_binary_data` 拖慢每次构建），改"平台图标生成 + 运行目录文件"双通道（与字体分发哲学一致） |
| 35 | **新建工程拷贝策略改为 CheckBox** | 拷贝开关与 M/S/B 同用 §5.2 扁平开关样式（全 UI 唯一 ToggleButton 长文本场景，观感与"开关按钮"不符） | **新增 CheckBox 样式（§5.2b）**：14×14 圆角方框 + 勾选态 `--accent` 填充与白色对勾 + 左侧标签文字；`drawToggleButton` 按组件命名（`setName("CheckBox")`）分派，其余 ToggleButton 不受影响 | 用户需求：表单选项应呈现为复选钮而非开关芯片。样式沿用 §8.5 自动化参数选择器复选框的既有视觉（方框尺寸/圆角/填充/边框同规格），仅补充白色对勾与文字色变化 |
| 36 | **混音台名称区移到底部** | 名称区位于通道条**顶部**（20px） | **移到底部**：推子之下 2px 间隔、20px 名称区（轨道色/静音变体背景，Master 为 accent 条）；路由/插槽/推子布局不变 | 用户需求：通道条名称应在底部（贴近推子，常见于硬件台与主流 DAW）。布局改动仅 `MixerStrips` 的 paint/resized 两处（普通条与 Master 条同步） |
| 37 | **拖放导入异步化（骨架 + 加载图标）** | 拖放导入在消息线程同步执行拷贝 + SRC 转换，多文件时 UI 卡死 | **立即放置骨架 clip**（无波形、`Clip::loading`，长度按文件头估算），显示旋转弧形加载图标（§8.1）；拷贝 + 重采样移至**单后台线程逐个执行**（`ProjectManager` 导入队列），完成经消息线程换入真实数据（`Track::setClipData`），失败则移除骨架。菜单导入与 `clip.import` RPC 仍同步 | 用户需求：拖动导入许多音轨后程序外观无响应。骨架模型与音频线程兼容（`renderClips` 对空 samples 跳过）；轨道数/编辑/撤销均不受影响（`loading` 为瞬态字段不落盘） |
| 38 | **拖放预览改为骨架指示** | 拖入时仅高亮鼠标所在 lane（`--accent` 25% + 描边），多文件/新轨道无指示，落点不可预知 | **每个文件一个半透明骨架**（§8.1 拖放预览行），进入视图立即显示、随鼠标实时移动；多文件按落点分轨预览，未创建轨道用 `--accent` 显示在将出现的位置；编组轨红色拒绝框。预览与 `filesDropped` 共用 `ArrangementView::dropTargetLanes` 解析，所见即所得 | 用户需求：进入编排视图即应看到骨架与导入位置指示，多个文件应有各自轨道上的多个骨架（即使轨道尚未创建）。文件长度在 `fileDragEnter` 读头估算一次并缓存，paint 不做 I/O |
| 39 | **电平表行程重划与检测窗口**（用户反馈迭代） | #27 的刻度：参考点 -6/-12/-24 dBFS 位于 0.80/0.60/0.33；检测为逐 block 瞬时绝对值峰值（UI 30Hz 指数衰减），跳动过快 | **行程重划**：常用区段 **0~-30 dBFS 占顶部 75%**（参考点 -6/-12/-30 dBFS 位于 0.90/0.80/0.25，-60 dBFS 底端；**顶部 20% 覆盖 0~-12 dBFS**——经用户实听反馈迭代：初版参考点 0.85/0.70 下大响度歌曲的 RMS 进不了顶部 20%，上调后 RMS 电平（一般低于峰值 8~10 dB）可进入）；**检测改窗口 RMS**：新增 `src/Utils/LevelDetector.h`（逐 block RMS 跨通道取最大 + 单极点平滑，**20ms** 时间窗口——初版 300ms 经用户两轮反馈缩短至 100ms/20ms，实时安全无锁无分配），接入 `TrackGainNode`（每轨）与引擎回调（master 总线），RPC `outputPeak` 语义随之变为窗口 RMS 电平（ControlApi.md 已同步） | 用户反馈：电平大多数时候集中在顶部、且峰值跳动过快。行程重划把常用混音区段（0~-30 dB）铺满顶部 75% 行程、更精细；检测窗口让表头像 VU 表一样平缓移动。**顺带修复**：旧 `peakToMeterLevel` 中段两段插值方向写反（`lowerPos - upperPos` 而非 `upperPos - lowerPos`），-6~-24 dBFS 的电平被映射到 80~100%、黄带几乎不可见——正是"集中在顶部"的根因；重写后按 `upperPos - lowerPos`（与推子函数一致）并核对了分段连续性 |
| 40 | **波形对比度 + 混音台通道条分隔线**（用户反馈迭代） | 波形白色 55%（近似原型 .waveform-bar 0.6）；通道条之间仅有 4px 面板色空隙（条各 reduced(2)），无任何分隔 | **波形白色 55%→80%**（`ArrangementViewRendering::drawWaveformInto`）；**通道条之间新增 1px `--divider` 竖直分隔线**——条间 4px 空隙居中（自条顶 24px 下至条底），仅相邻条之间绘制（轨道少、条未排满的空白区不画），`MixerPanel::paint` 实现 | 用户反馈：波形与深色片段背景对比度太低；通道条密集排布时难以分辨。分隔线沿用既有 `--divider` token（§2.5），未新增常量 |
| 41 | **波形 100% + 混音台紧凑化**（用户反馈迭代） | #40 的波形白色 80%；通道条宽 110px（#2 定）、insert/send 插槽文字 14px、INSERT/SENDS 标签 14px、标签行 24px | **波形白色 80%→100%（纯白）**；**通道条宽 110→94px（-15%）**（`MixerPanel::resized` 的 `stripWidth`）；**insert/send 插槽文字 14→13px**（`MixerStripComponents` 插槽/发送标签）；**区域标签 14→13px**（Track/Master 条 paint 的 INSERT/SENDS/POST-FADER）；**标签行 24→20px**（Track/Master 条 resized + `computeStripHeightBudget` 的 `labelHeight`） | 用户反馈：波形对比度仍不足（80% 不够，直接提满）；通道条偏宽、insert/send 区域文字与标题行偏高——整体紧凑化后同宽度可容纳更多通道。13px 为字号阶梯最小档（`fontXs`）；"POST-FADER" 标签在 94px 条内空间较紧（右缘可能截断，后续如需再压缩可考虑缩短文案） |
| 42 | **插槽旁路改为 LED 圆点**（用户反馈迭代） | 插槽 Bypass 为 20×20px 文字 "B" toggle 芯片（开启=旁路，`--state-bypass` 橙），占空间大 | **改为 `BypassDot` LED 圆点**：6px 圆点、热区 12×插槽全高（点击手感不变，仅视觉缩小）；**高亮 `--state-success` 绿 = 插件启用、熄灭 `--text-tertiary` 灰 = 旁路**（语义与旧 "B" 芯片相反——旧为"开启=旁路"）；悬停/按下 1px 圆环（`--border-default`/`--accent`）提示可点击。toggle 状态仍为"ON=bypassed"（引擎同步不变，仅绘制翻转）；LAF `drawToggleButton` 的 "B" 分派随之移除。**间距迭代**：初版热区 16+4px 间距 → 14+2px（用户反馈仍大）→ **12px 热区 + Label 内边距归零**（`setBorderSize({})`，插槽与发送标签同修）——根因是 JUCE Label 默认 5px 内边距使名称远离圆点（用户直觉"文本未左对齐"实际是内边距） | 用户反馈：bypass 按钮太占地方；圆点与名称间距偏大。LED 语义符合功能色系统（`--state-success`=正常/就绪，插件启用即"正常"）；旁路用熄灭表达更直观。`--state-bypass` 色值保留于色板（当前无使用者） |

## 11. 设计决策溯源

> 本节合并自早期设计文档（`design-language.md` 设计语言规范与 `design-notes.md` 设计说明，UI 设计初期的头脑风暴产物，已并入本文档并删除原目录）的设计意图与决策理由。本节仅作**溯源**——了解"为什么这么做"，便于新增改动时保持设计连贯；规则本体以上文 §1–§9 为准，冲突时以本文档实现规格为准。

### 11.1 三层背景体系

从旧 UI 的单层基底（`#1E1E2E`）深化为三层背景（§2.1：`--bg-base` → `--bg-panel` → `--bg-surface`）。理由：旧实现面板与背景色差过小（`#1E1E2E` vs `#2A2A3C`），层次不清晰；三层体系让用户自然区分 **窗口背景 → 面板背景 → 控件底层** 的层级关系。

### 11.2 主题色

延续既有紫色调，从原 `#7C4DFF` 微调为 `#6C5CE7`（§2.2）——降低饱和度以减少视觉疲劳。换主题只改 `accentColour` 一处即整体联动（§9.4）。

### 11.3 等宽字体与数值对齐

DAW 中 BPM、播放位置、采样率等数值频繁需要列对齐，等宽字体保证对齐——这是 MiSans 选型与 §3.1"数字等宽（tabular）"要求的出发点，也是"全 UI 单一字体"决策的原因（早期方案为系统字体栈 + 中文回退 Microsoft YaHei，见 §10 #1）。

### 11.4 4px 栅格

基础单位 4px（§4.1）：JUCE 默认像素对齐绘制，4px 倍数避免亚像素渲染导致的模糊，与既有代码的 4/8/12px 间距习惯一致。

### 11.5 微圆角

统一 ≤3px 级微圆角、不做大圆角卡片（§4.3）：极客风格偏向直角/微圆角，大圆角会削弱专业感。

### 11.6 功能色语义化

功能状态色（§2.3）严格承载语义，不做装饰用途：红=静音/错误/播放头、黄=独奏、橙=插件旁路、紫=选中/激活。

### 11.7 文字渲染

全部文字抗锯齿渲染（JUCE 默认开启），保证高密度界面（§1 信息密度）下文字清晰；§3.3 字重分级用于标题/数值的层级强调。

### 11.8 HTML 原型

早期设计阶段的 HTML 原型保留在 **`docs/prototypes/`**：`main-interface.html`（主界面 1:1 布局）、`audio-settings.html`（音频设置弹窗）。可直接在浏览器打开预览布局与 Resize 行为（拖动窗口边缘验证）；实现已按本文档规格落地，原型仅供追溯。
