# Mixotype UI 设计规范 v1.1

> **本文档是 UI 视觉与布局的唯一权威规范**：全部颜色/字体/间距/布局规格、控件样式与设计决策集中于此；HTML 原型（`../../docs/prototypes/*.html`）仅供追溯；设计意图溯源见 [§10](#10-设计意图溯源)。
> **任何涉及 UI 的代码更改必须符合本文档**；代码实现位置与 token 名称见 [§9 代码实现映射](#9-代码实现映射)。
> 配套文档：[Agents.md](../../docs/Agents.md)（全局工作手册）、[ControlApi.md](../ControlAPI/ControlApi.md)（接口契约）、[AGENTS.md](AGENTS.md)（本模块指南）。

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
10. [设计意图溯源](#10-设计意图溯源)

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
| `--strip-selected` | 由 `--bg-panel` 派生 | `selectedStripColour()` = `panelColour.interpolatedWith(accentColour, 0.07f)` | 选中通道条背景（§8.2：panel 微亮 + 弱 accent 调色，**计算派生**） |

### 2.3 功能状态色（语义化，禁止他用）

| Token | 十六进制 | JUCE 常量 | 语义 |
|-------|---------|-----------|------|
| `--state-success` | `#00C853` | `stateSuccess` | 正常/就绪 |
| `--state-warning` | `#FFB300` | `stateWarning` | 信号接近削波、**分割工具预览线**（§8.1） |
| `--state-error` | `#FF5252` | `stateError` | 错误/**静音激活**、**播放头** |
| `--state-solo` | `#FFD740` | `stateSolo` | **独奏激活**（其上文字用 `#1A1A24` 深色保证对比） |
| `--state-bypass` | `#FF8A65` | `stateBypass` | **插件旁路激活** |
| `--meter-low` | `#3D7BFF` | `meterLowColour` | 电平表渐变低端（蓝，-60 dBFS 条底） |
| `--meter-high` | `#FF5252` | `meterHighColour` | 电平表渐变高端（红，0 dBFS 条顶；与 `--state-error` 同值） |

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

- **特性**：专为屏幕 UI 设计的现代黑体，中文笔画方正、西文清晰舒展；**数字等宽（tabular）**，BPM/播放位置/时间刻度等数值列对齐不受影响（选型原因见 §10.3）
- **分发与加载**：**运行目录资源文件，不嵌入 exe**——构建时 CMake `POST_BUILD` 将两个 TTF（Regular 7.9MB + Bold 7.8MB）复制到 exe 目录，发布时须与 exe 同目录；`getUiTypeface` 惰性从 **exe 目录**读取（`hostApplicationPath` 所在目录，`loadFileAsData` + `Typeface::createSystemTypefaceFor`，首次调用解析并缓存 Typeface），**文件缺失时回退系统字体**并记一次日志
- **字重**：Regular 与 Bold 两字重——bold 请求直接加载 Bold TTF（非合成加粗）

### 3.2 字号阶梯（JUCE 常量）

| Token | 字号 | JUCE 常量 | 用途 |
|-------|------|-----------|------|
| `--text-xs` | 13px | `fontXs`（兼容名 `smallFontSize`） | 最小辅助文字（M/S/B 开关、片段标签） |
| `--text-sm` | 14px | `fontSm`（兼容名 `labelFontSize`） | 控件内标签、区域标题、面板标题、插槽文字、菜单项、下拉框 |
| `--text-base` | 15px | `fontBase` | 主要文字（列表项、按钮、菜单栏、轨道名加粗时）；**ComboBox 文字**（§5.3） |
| `--text-md` | 16px | `fontMd` | 次要标题、轨道名；**表单页文字**（§8.8：行标签/TextEditor/复选钮/状态栏） |
| `--text-lg` | 18px | `fontLg`（兼容名 `headerFontSize`） | 重要数值（播放位置、BPM） |
| `--text-xl` | 20px | `fontXl` | 大数值（规范预留） |
| `--text-title` | 40px | `fontTitle` | 欢迎页大标题问候语（§8.7） |

> **换挡只需改 `MixotypeLookAndFeel` 对应常量**；控件固定高度与字号联动（插槽 26px、行高 24px、名称区 24px 等，见 §5/§6 各表）。
>
> **字号与文本框高度配对规则**：MiSans 行高 ≈ **1.33 × 字号**（ascender 1044 / descender 282 / upem 1000）——文本框高度（含 1px 边框）必须保证内容区 ≥ 行高 + ~1px，且不要超出过多产生留白。常用配对：13px ↔ 20px、14px ↔ 24px、15px ↔ 24px、16px ↔ 24px、18px ↔ 28px（见表 15/5.4b/5.12/6.4/6.6/8.8 各栏）。

### 3.3 字重与渲染规则

**字重分级**（MiSans 实际字重；用途见 §10.7）：

| 字重 | 值 | 用途 |
|------|-----|------|
| Regular | 400 | 默认文字 |
| Medium | 500 | 轨道名（§5.7） |
| SemiBold | 600 | 面板标题、区域标签、分组标题（TRACKS/MIXER、INSERT/SENDS、BPM/Snap Precision/Snap Mode、插件浏览器分组，见 §5.7/§5.12） |
| Bold | 700 | 数值显示与强调（播放位置、BPM、轨道名加粗时；`juce::Font::bold` 标志） |

- 文字全部抗锯齿渲染（JUCE 默认开启），保证高密度界面下文字清晰（见 §10.7）
- **禁止文本水平压缩**：`MixotypeLookAndFeel` 构造时调用 `juce::Font::setDefaultMinimumHorizontalScaleFactor(1.0f)`——JUCE 默认 0.7 会把超宽文本水平压缩（"被压窄"），规范强制 1.0：超宽文字以自然宽度渲染、尾部干净截断（DAW 标准行为）。**按钮文字同样禁止压缩/缩小字号**（`drawButtonText` 以最小缩放 1.0 单行绘制），显示不下以**省略号**截断（§8.8）——解决方式是缩短文案而非缩小字体
- 按钮字体按文字分派（`getTextButtonFont`）：`Play/Pause/Stop/Loop` → 14px；其余（含轨道头 "+" 加号按钮）→ 15px；插件浏览器模式 tab 文字 14px 由 `ModeTabBar` 自绘（§5.12）
- ComboBox 文字：`getComboBoxFont` → 15px（轨道名/参数名含中文时仍由内嵌字体渲染）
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
| `--space-5` | 20px | `space5` | 面板内边距（偏好设置弹窗） |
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
| 尺寸 | M/S 按钮 32×24px（混音台、轨道头与编排视图底部条全局 M/S，§6.4/§6.5 左对齐）、Follow 24×24px 方形（图示按钮，§6.8） |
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
| 文字 | 等宽 16px 左对齐；未勾选 `--text-secondary`，勾选 `--text-primary` |
| 交互 | 同 ToggleButton（点击切换勾选态） |
| 使用处 | 新建工程对话框的拷贝策略（§8.5）；偏好设置弹窗音频页的通道/MIDI 复选列表行（§8.4）；自动化参数选择器的行内复选沿用同规格绘制 |

样式分派：`MixotypeLookAndFeel::drawToggleButton` 对命名（`setName`）为 `"CheckBox"` 的 ToggleButton 绘制此样式，其余走 §5.2 功能色分派。

### 5.3 ComboBox（下拉框）

| 属性 | 值 |
|------|-----|
| 高度 | 22px（混音台输出路由 24px） |
| 圆角 | 3px |
| 内边距 | 4px 8px |
| 背景/边框 | `--bg-surface` + 1px `--border-default` |
| 文字 | `--text-primary`，等宽 15px |
| 箭头 | 右侧 10px 区域，6×4px chevron，`--text-secondary` |

**下拉菜单**：背景 `--bg-elevated`；选中项 `--accent-muted`；文字 `--text-primary`；字体等宽 13px。

### 5.4 LinearSlider（线性滑杆——推子/横向滑杆）

| 属性 | 值 |
|------|-----|
| 轨道 | 4px 宽、2px 圆角、`--bg-surface` |
| 填充 | `--accent` 90% 透明度；垂直推子**从底部**增长，横向滑块**从左端**增长 |
| 滑块 | 12×12px、3px 圆角、`--text-primary` 填充 |

**Pan 滑杆**（混音台）：额外绘制 50% 处 1px×8px `--text-tertiary` 中央刻度，accent 填充从中心向当前值方向延伸。滑杆下方 15px 示数行（等宽 13px `--text-secondary`，样式见 §8.2）。

### 5.4b 数值示数行（ValueReadout，混音台 pan/推子下方）

| 属性 | 值 |
|------|-----|
| 高度 | 20px（布局位置见 §6.6；pan 示数行计入高度预算 `fixedBetween`；推子示数在推子区域内底部，推子行程相应缩短，推子保底不受影响。20px 是容纳 13px 行高（≈17px）的最小网格尺寸，见 §3.3 配对规则） |
| 字号/颜色 | 等宽 13px、`--text-secondary`、透明背景无边框、居中 |
| 文本 | 30Hz 引擎状态投影（`updateFromTrack` / `refreshFromEngine` 格式化回写，RPC/自动化等外部变更即时反映） |
| 编辑 | 双击弹出覆盖式 TextEditor（同重命名 overlay：Enter/失焦提交）；提交解析后写引擎（一次编辑 = 一个撤销动作）；非法输入提交后回退引擎值 |
| 显示规则 | 见 §8.2 数值示数 |
| 输入规则 | 见 §8.2 数值示数（不区分大小写、忽略空格） |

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
| 区域标签（INSERT/SENDS 13px；BPM、Snap Precision、Snap Mode、Time Sig 14px） | 13/14px | SemiBold | `--text-secondary` |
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
| 文字 | 13px 等宽、`--text-primary`（`--text-xs`） |
| Bypass 指示灯 | **6px LED 圆点**（`BypassDot`）：热区 12px 宽 × 插槽全高、与名称间距 0（Label 内边距归零——JUCE Label 默认 5px 内边距会使名称远离圆点）；**高亮 `--state-success` 绿 = 插件启用**，熄灭 `--text-tertiary` 灰 = 旁路；悬停/按下 1px 圆环（`--border-default`/`--accent`） |
| 右键菜单 | **Bypass**（旁路切换）/ **Open Editor**（打开插件编辑器）/ **Copy Parameters**（复制该效果器全部参数值至混音台剪贴板，不改工程状态、不进撤销栈）/ **Paste Parameters**（把剪贴板参数应用到目标效果器——**仅当目标与剪贴板为同一效果器（相同插件 id，任一次插入链、任意轨道）时可用**，应用全部参数为一次撤销动作）/ **Move Up** / **Move Down**（链内重排）/ **Remove**（移除，同时关闭其编辑器）；pre/post 链、普通条与 master 条共用同一菜单 |
| 拖拽重排 | 插槽主体左键按住后垂直拖动超过阈值进入重排（压暗/插入线/落点判定同轨道列表行拖拽，§6.4）；松手提交——引擎一次拓扑更新（`Engine::reorderPluginOnTrack`/`reorderPostFaderPluginOnTrack` 冒泡移动、自动化参数与曲线跟随实例）、撤销栈记录，链序变化经 30Hz 引擎同步重建；普通点击（未超过阈值）打开插件编辑器（`showPluginWindow`）。Ctrl+点击不触发拖拽；Bypass LED 点击仍为旁路切换。普通条 INSERT 与 master 的 PRE/POST 列表同规则 |

**链列表插件拖放（INSERT / PRE / POST 列表 = 效果器拖放区）**：链列表容器（`InsertSlotList`，普通条 INSERT 与 master 的 PRE/POST 共用）是**效果器拖放区**——容器高度铺满可视区保证空白可命中（同 SendSlotList 规则），从插件浏览器拖效果器到列表的**槽位或空白处**均添加到该链**末尾**：普通条 INSERT 与 master PRE 走推子前链、master POST 走推子后链，一次撤销动作（30Hz 引擎同步重建显示）。拖到列表之外（标签行/M/S/推子/名称区）由面板兜底（`MixerPanel::itemDropped`）：普通条路由到该轨推子前链；master 上落点在 POST-FADER 区域（`getPostFaderArea`）路由到推子后链，其余区域路由到推子前链

**SendSlot（发送条目，与 insert 条目同构）**：

| 属性 | 值 |
|------|-----|
| 结构 | 左侧 **6px LED 圆点**（同 BypassDot 绘制：热区 12px 宽 × 插槽全高）+ 右侧目标名（master 显示 "Master"，group/FX 显示轨道名） |
| 开关 LED | 点击切换该发送的静音/启用：**绿灯 = 发送启用**，灰灯 = 静音；toggle 状态与引擎 `send muted` 同步（30Hz 引擎投影）——RPC/自动化静音后 LED 同步熄灭 |
| 左键点击 | 弹出**发送控制弹窗**（SendControlPopup，CallOutBox 锚定插槽）：增益 + 声像两个横向滑杆，各带双击可编辑数值示数；增益滑杆为 dB 对数刻度（与推子同一映射，`GainConversions.h`）、声像滑杆带中央刻度（同混音台 Pan 滑杆）；标题 "Send to \<目标名\>"；30Hz 引擎投影同步（弹窗打开期间 RPC/自动化改动即时反映） |
| 右键菜单 | **Retarget...**（重定向目标，复用 "+" 的发送目标列表）+ **Remove Send** |
| 拖拽 | 无（发送不拖动重排） |
| 空白处拖放 | Send 列表**空白处**（非已有插槽上）是**效果器拖放区**（`TrackStrip::SendSlotList`，容器高度铺满可视区保证空白可命中）：从插件浏览器拖效果器到此处自动创建一条 **FX 轨**（默认名 "FX \<id\>"，追加到轨道序尾），效果器插入该 FX 轨的 INSERT 链，并把本轨**发送到该 FX 轨**——一次撤销动作；拖到已有插槽上不响应（插槽点击负责重定向/移除） |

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
| 搜索框 | 24px 高、3px 圆角、`--bg-surface` 背景 + `--border-default` 边框、等宽 15px、占位符 `--text-tertiary`（24px 是容纳 15px 行高（≈20px）的最小网格尺寸，见 §3.3 配对规则） |
| Tab 栏 | 28px 高、三个等宽分段**连成一体**（无间距）构成单个 tab 控件：共享 1px `--border-default` 外框（3px 圆角）+ 段间 1px `--divider` 分隔线；激活段 `--accent` 底 + `--text-on-accent` 文字，非激活段 `--bg-surface` 底 + `--text-primary` 文字、悬停 `--bg-hover`；文字等宽 14px。实现为自绘组件 `ModeTabBar`（`PluginBrowser` 内部类）：左键/方向键切换、Space/Enter 确认 |
| 列表项 | 24px 行高、等宽 15px、`--text-primary` |
| 分组标题 | 14px SemiBold、`--text-secondary` |
| 选中项 | `--accent-muted` 背景 |

### 5.13 自定义风格窗体（ChromeWindow）

独立窗体的统一样式（取代原生标题栏）：**偏好设置弹窗（Preferences）、新建工程对话框、导出对话框、消息对话框、删除自动化曲线窗口**使用；后续新增独立窗体一律用本控件。**插件编辑器与混音台浮动窗口使用同家族的变体**（PluginWindow 见 §5.13b、MixerWindow 见 §5.13c）——同为 `ChromeWindowBase` 子类，共享拖动协调/关闭按钮/边框行为；标题栏同样带 "Mixotype" 品牌字但更窄（24px）、不显示产品图标、窗口始终置顶、不进任务栏、未处理按键转发给主窗体。**进度对话框 ProgressDialog 为无关闭按钮的模态变体**（见 §5.13d）。

| 属性 | 值 |
|------|-----|
| 标题栏高度 | **26px** 固定（`ChromeWindow::titleBarHeight`，偏细，与菜单栏 28px 同级） |
| 标题栏背景 | `--bg-panel` + 底部 1px `--divider`（与菜单栏 §5.10 同构） |
| 产品图标 | **最左侧**，18px 方（标题栏高 − 2×4px 边距，垂直居中），`stretchToFit` 绘制（方图）；来源 = `DocumentWindow::setIcon(MixotypeLookAndFeel::getAppIcon())`（运行目录 `logo.png` 惰性加载，缺失不绘制） |
| 品牌字 | 图标右侧 8px（`--space-2`）起 **`Mixotype`**，等宽 14px **Bold**、**`--accent`** 主题色；其后 8px（`--space-2`）为窗口名（等宽 14px、`--text-secondary`，超宽截断） |
| 关闭按钮 | 最右侧，宽 = 标题栏高 × 1.2、占满标题栏高；常态透明 + X 图标 `--text-secondary`；悬停/按下 **`--state-error` 红底**（按下略深）+ X 白色；X 为按钮中心正方形框内 45° 对角线、1.5px 描边；**不随窗口激活态禁用**——窗口持有原生子窗口（如插件 host 编辑器）时 JUCE 会误判窗口失活，禁用按钮会吞掉 hover/点击（`ChromeWindow::activeWindowStatusChanged` 强制恢复） |
| 窗口边框 | 四周 1px `--border-default`（无原生标题栏时窗口无系统边框，自绘区分桌面） |
| 交互 | **拖动标题栏移动窗口**（JUCE `ComponentDragger` 内建）；可缩放窗口带右下角缩放手柄；双击标题栏无操作（无最大化按钮） |

实现分工：共享窗口行为（非原生标题栏、标题栏拖动协调、关闭按钮常驻可用、自绘 1px 边框）在 `src/UI/Windows/ChromeWindowBase.h/cpp`（`DocumentWindow` 子类，纯 JUCE 无平台代码）；ChromeWindow 只添加品牌化标题栏（产品图标 + 品牌字，绘制在 `MixotypeLookAndFeel::drawDocumentWindowTitleBar`，关闭按钮经 `createDocumentWindowButton`，§9.2）。关闭回调经 `callAsync` 延迟执行——宿主可在回调中安全销毁窗口（插件编辑器窗口的宿主同样如此，见 §5.13b）。

**拖动协调**：标题栏命中测试返回 client（`findControlAtPoint` 覆盖）使拖动走 JUCE `ComponentDragger`（消息循环内）而非 Windows 系统标题栏拖动（系统拖动跑在嵌套模态循环里，会持续派发 30Hz 面板同步定时器导致拖动卡顿）；拖动期间（`ChromeWindowBase::isAnyWindowBeingDragged()`，SafePointer 防拖动中窗口被销毁泄漏）主界面各 30Hz 面板同步定时器跳过当次 tick，保证消息循环全部让给拖动。

### 5.13b 插件编辑器窗口（PluginWindow）

插件编辑器宿主为**真实顶层窗口**（`src/UI/Windows/PluginWindow.h/cpp`，`ChromeWindowBase` 子类，`DocumentWindow` 家族，纯 JUCE 无平台代码）——插件编辑器是 OS 子窗口，窗口的移动/缩放/焦点/z 序行为由正规窗体类本身提供，不围绕 `Component` 手工实现窗口行为。插件编辑器窗口与 ChromeWindow 同家族（共享 §5.13 的拖动协调与边框），差异是：标题栏更窄且无产品图标、窗口始终置顶、不进任务栏、未处理按键转发给主窗体。

| 属性 | 值 |
|------|-----|
| 标题栏高度 | **24px** 固定（`PluginWindow::titleBarHeight`，比 ChromeWindow 26px 更窄——无图标，只需品牌字与标题文字） |
| 标题栏内容 | **无产品图标**（不调 `DocumentWindow::setIcon`）；左侧主题色加粗 "Mixotype" 品牌字 + 窗口标题（等宽 14px、`--text-secondary`、超宽截断）——与 ChromeWindow 同构（§5.13），绘制在 `MixotypeLookAndFeel::drawDocumentWindowTitleBar`（§9.2） |
| 窗口标题 | **`Insert - <插件名>`**（插件实例的编辑器窗口命名规则） |
| 标题栏背景 | `--bg-panel` + 底部 1px `--divider`（与 ChromeWindow 标题栏同构） |
| 标题栏右侧按钮 | **自右向左**：关闭按钮（`ChromeCloseButton`：常态透明 + X `--text-secondary`；悬停/按下 `--state-error` 红底 + 白 X）→ **图钉按钮**（`PluginWindow::PinButton`：可切换激活——常态无背景 + 图钉图标 `--text-secondary`、悬停/按下 `--accent`；**激活态** `--accent-muted` 背景 + `--accent` 图标（同 §5.6 开启态功能色背景惯例），悬停提示随状态切换 "Pin window (stays open when another editor opens)" / "Unpin window (...)"）。图标为 `pin.svg` 转译 Path（`UiHelpers::pinPath`，§7.5b），描边随图标尺寸等比缩放（2/24）、圆头圆角；按钮为窗口子组件、在 `resized()` 中置于关闭按钮左侧（JUCE 9 标题栏按钮槽仅容纳标准三按钮，无法经 DocumentWindow 机制添加自定义按钮——同 §5.13c 停靠按钮）；无最大化按钮 |
| 单例规则 | **同一时刻最多一个未激活图钉的编辑器窗口**：为另一个插件打开编辑器前，关闭所有未激活图钉的已开窗口（`MixerPanel::showPluginWindow` 经 `isPinned()` 判定后擦除，窗口析构时释放编辑器）；**图钉激活的窗口保留**——可与新窗口并存，便于并排对比多个插件界面。图钉为窗口生命周期内瞬态状态，关闭窗口即丢失（不持久化） |
| 窗口边框 | 四周 1px `--border-default`（`ChromeWindowBase::paint` 自绘） |
| 置顶 | **始终置顶**（`setAlwaysOnTop(true)`——Windows 为 HWND_TOPMOST，X11 peer 重建带置顶提示） |
| 任务栏 | **不进任务栏 / Alt+Tab**：peer 创建时不带 `ComponentPeer::windowAppearsOnTaskbar` 样式标志（`PluginWindow::getDesktopWindowStyleFlags` 覆盖清除）——Windows 为工具窗口（WS_EX_TOOLWINDOW）、X11 为 `_NET_WM_STATE_SKIP_TASKBAR` |
| 快捷键 | **未处理按键转发主窗体**：焦点在窗口内（含插件界面）时按键先走 JUCE 正常分发链（焦点组件 → 各级祖先，本窗口控件优先），全部无人接收的按键转发给主窗体内容（`MainContent` 的全局快捷键处理，`PluginWindow::keyPressed`）——Space、Ctrl+S/O/N/Z/Y、Home/End 在插件编辑器聚焦时照常生效，主流 DAW 交互惯例。原生插件界面（非 JUCE 控件）内的按键由插件自身处理，不经过 JUCE 分发链，不参与转发 |
| 交互 | 标题栏拖动移动、四边/四角拖拽缩放（`ChromeWindowBase`：标题栏命中测试走 JUCE `ComponentDragger`，拖动期间 30Hz 面板同步暂停，§5.13 拖动协调）；打开/重复打开 `toFront(true)` 置顶并聚焦；首次打开在主窗体内居中 |
| 内容 | `setContentOwned(content, resizeToFit)`：窗口包裹内容并**跟随内容尺寸变化**（插件 editor 异步上报 UI 尺寸时窗口自动调整） |

实现分工：共享窗口行为在 `src/UI/Windows/ChromeWindowBase.h/cpp`；插件特定行为（窗口标题、置顶、任务栏标志、按键转发、图钉按钮与单例豁免）在 `src/UI/Windows/PluginWindow.h/cpp`；标题栏绘制在 `MixotypeLookAndFeel::drawDocumentWindowTitleBar`、关闭按钮为 `MixotypeLookAndFeel::ChromeCloseButton`（§9.2）、图钉按钮为 `PluginWindow::PinButton`（自绘，同 §5.13c 停靠按钮模式）。宿主：`MixerPanel::showPluginWindow` 创建窗口并把主窗体内容（MainContent，即混音台面板的父组件）作为按键转发目标，打开前按单例规则关闭未激活图钉的已开窗口（`isPinned()`）；重复打开 `toFront(true)` 置顶并聚焦。

### 5.13c 混音台浮动窗口（MixerWindow）

混音台可弹出为**真实顶层窗口**（`src/UI/Windows/MixerWindow.h/cpp`，`ChromeWindowBase` 子类）。停靠底部栏时，混音台标题行（§6.6）右侧的**无背景弹出按钮**（右上箭头 ↗）点击后把面板重挂载进本窗口（`setContentNonOwned`，非拥有——浮动期间面板状态原样保留：分割条用户值、插件编辑器窗口、混音台高度）；窗口标题栏的**左下箭头**（↙）把面板**停靠回底部栏**（以窗口当前内容高度、钳制在面板 300–800px 范围），**关闭按钮**隐藏混音台面板（关闭/重新显示行为见下"交互"行）。与 PluginWindow 同族（共享 §5.13 拖动协调/边框/标题栏绘制），差异是标题栏按钮组。

| 属性 | 值 |
|------|-----|
| 标题栏高度 | **24px** 固定（`MixerWindow::titleBarHeight`，同 PluginWindow） |
| 标题栏内容 | **无产品图标**（不调 `DocumentWindow::setIcon`）；左侧主题色加粗 "Mixotype" 品牌字 + 窗口标题 **`Mixer`**（等宽 14px、`--text-secondary`）——绘制在 `MixotypeLookAndFeel::drawDocumentWindowTitleBar`（§9.2） |
| 标题栏右侧按钮 | **自右向左**：关闭按钮（`ChromeCloseButton`，同 §5.13b）——**隐藏混音台面板** → **最大化/还原按钮**（`ChromeMaxButton`——常态透明 + 方形描边图标、悬停 `--bg-hover` + `--text-primary`；全屏时切换双矩形还原图标，非破坏性操作不用红）→ **停靠按钮**（`MixerWindow::DockButton`，左下箭头 ↙ 1.5px 描边自绘，**无背景——与混音台标题行右上箭头同风格**：常态 `--text-secondary`、悬停/按下 `--accent`，悬停提示 "Dock Mixer"）——**停靠回底部栏**。停靠按钮为窗口子组件、在 `resized()` 中置于标准按钮左侧（JUCE 9 标题栏按钮槽仅容纳标准三按钮，无法经 DocumentWindow 机制添加自定义按钮） |
| 窗口边框 | 四周 1px `--border-default`（`ChromeWindowBase::paint` 自绘） |
| 置顶 | **始终置顶**（`setAlwaysOnTop(true)`——同 PluginWindow） |
| 任务栏 | **不进任务栏 / Alt+Tab**：peer 创建时不带 `ComponentPeer::windowAppearsOnTaskbar` 样式标志（`MixerWindow::getDesktopWindowStyleFlags` 覆盖清除）——同 PluginWindow |
| 快捷键 | **未处理按键转发主窗体**（`MixerWindow::keyPressed` → `MainContent::keyPressed`）：浮动混音台聚焦时 Space、Ctrl+S/O/N/Z/Y、Home/End 照常生效 |
| 交互 | 标题栏拖动移动、四边/四角拖拽缩放（`ChromeWindowBase`，最小 320×240）；首次打开为固定适中尺寸 **720×420**，在主窗体内居中；关闭（X）经 `callAsync` 回调把面板重挂载回主窗体布局、隐藏混音台并销毁窗口（同走带栏开关；重新显示经走带栏开关停靠回底部栏）；左下箭头经同一延迟回调把面板重挂载回主窗体布局、以窗口当前高度停靠回底部栏并销毁窗口 |
| 内容 | 停靠的 `MixerPanel`（含其 24px 标题行）填充窗口标题栏以下区域 |

实现分工：窗口特定行为（标题、按钮组、任务栏标志、按键转发、停靠按钮定位）在 `src/UI/Windows/MixerWindow.h/cpp`；`MixerPanel` 标题行按钮（`MixerPanel::UndockButton` 弹出 / `MixerPanel::CloseButton` 关闭）经 `onUndockRequested`/`onCloseRequested` 回调交给 `MainContent`：弹出经 `MainContent::floatMixerWindow` 创建窗口、关闭经 `MainContent::setMixerVisible(false)` 隐藏（与走带栏开关同路径）、`MainContent::closeMixerWindow(hidePanel)` 回收浮动窗口（左下箭头传 false = 停靠、关闭按钮与走带栏开关传 true = 隐藏）；浮动期间标题行两按钮隐藏（窗口标题栏已有停靠/关闭按钮）、底部栏区域归编排视图。浮动为瞬时 UI 状态（非工程状态、不持久化）：关闭工程回到欢迎页前先停靠回底部栏；走带栏混音台开关在浮动时读作"已开"，切换关闭与窗口关闭按钮同路径（隐藏混音台）。

### 5.13d 进度对话框（ProgressDialog）

工程打开加载插件与导出音频时显示进度的**模态弹窗**（`src/UI/Windows/ProgressDialog.h/cpp`，`ChromeWindowBase` 子类）。标题栏与 PluginWindow 同构（24px、无产品图标），**没有关闭按钮**——运行中的操作拥有窗口生命周期，用户不可提前关闭（唯一例外：**导出窗口的取消按钮**，见下）；**模态**——打开期间其他窗口不可交互，同时充当"操作进行中"守卫。

| 属性 | 值 |
|------|-----|
| 标题栏高度 | **24px** 固定（同 PluginWindow，`ProgressDialog::titleBarHeight`） |
| 标题栏内容 | **无产品图标**；左侧主题色加粗 "Mixotype" 品牌字 + 窗口标题（等宽 14px、`--text-secondary`，超宽截断）——同 PluginWindow（§5.13b），绘制在 `MixotypeLookAndFeel::drawDocumentWindowTitleBar`（§9.2） |
| 标题栏按钮 | **无**（`requiredButtons = 0`，无关闭按钮） |
| 窗口 | 固定 360 宽、不可缩放（无缩放手柄）、主窗体内居中；高度 104px（无取消按钮）或 **136px**（导出窗口，多出取消按钮行） |
| 内容底 | `--bg-elevated`（同消息对话框）；内边距 20px（`--space-5`） |
| 第一行 | 状态文本：等宽 15px（`--text-base`）`--text-primary` 左对齐（`statusLabel`） |
| 第二行 | 进度条：8px 高、3px 圆角（`--radius-md`），`--bg-surface` 轨道 + `--accent` 90% 填充（同滑杆填充手法 §5.4）——`juce::ProgressBar` 线性样式，绘制在 `MixotypeLookAndFeel::drawProgressBar`（§9.2），数值由进度条自身 30ms 定时器轮询刷新 |
| 取消按钮 | **仅导出窗口**（`show` 传 `cancellable = true`）：进度条下方第三行**右下角** TextButton "Cancel"（72×24px，§5.1 规格）；点击置起取消标志（`ProgressDialog::isCancelRequested`——运行操作所在线程每 block 轮询，中断渲染并删除临时文件）、按钮禁用、状态文本切换为 "Cancelling..."；中断后窗口由导出控制器关闭，用户取消不算错误、不弹错误框 |
| 模态 | **是**（`enterModalState`，同消息对话框） |
| 生命周期 | **fire-and-forget 单例**（消息线程）：`show(title, text, cancellable = false)` 打开（标题不同则替换当前窗口；新窗口取消标志复位）、`update(title, text, progress)` 更新文本与进度（0..1；仅当打开的窗口标题一致——各控制器只操作自己打开的窗口）、`dismiss(title = "")` 关闭并自销毁（带标题时仅关闭匹配窗口，避免误关其他控制器的窗口）；同一时间最多一个进度窗口 |

使用处（均为消息线程驱动）：

- **工程打开插件加载**："Loading Plugins"——`MainContent` 4Hz 定时器按 `ProjectManager::getPendingPluginCount` 驱动：有骨架待实例化时打开、显示 "Loading plugins (N/M)"、全部就绪自动关闭（首见骨架数记为总进度分母）。**不可取消**——插件实例化中断会留下不完整工程。
- **导出音频**："Export"——导出在工作线程执行（消息线程保持响应、进度窗口得以动画），渲染进度与重编码收尾经 `callAsync` 节流回传更新，完成/失败/取消后关闭（进度分段与节流频率见 ../Audio/AGENTS.md §3.6）；**带取消按钮**——点击中断导出、删除临时渲染文件与未完成的目标文件，关闭窗口不报错误。

实现分工：窗口行为（无按钮标题栏、模态、文本+进度条内容）在 `src/UI/Windows/ProgressDialog.h/cpp`（共享行为在 ChromeWindowBase）；进度条绘制在 `MixotypeLookAndFeel::drawProgressBar`（§9.2）。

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
│ Menu Bar                                                      │
├─────────────────────────────────────────────────────────────┤
│ Tool Bar (Timebase | Time Sig | Snap Precision | Snap Mode | Follow | Tool ▮▮▮ | Clip Process ▮▮▮▮▮) │
├──────────────┬──────────────────────────────┬───────────────┤
│ Track Panel  │    Arrangement View          │ Plugin Browser│
│ (可拖拽宽度)  │    (双向拉伸)                  │ (可拖拽宽度)  │
├──────────────┴──────────────────────────────┴───────────────┤
│ Arrangement Bottom Bar (全宽：全局 M/S | 预设下拉 | Zoom | 滚动条) │
├─────────────────────────────────────────────────────────────┤
│ Mixer Panel (纵向可拖拽调整高度)                               │
├─────────────────────────────────────────────────────────────┤
│ Transport Bar (播放控制组整体居中)                              │
└─────────────────────────────────────────────────────────────┘
```

各面板尺寸与缩放范围见 §6.3。

### 6.2b 无工程状态（欢迎页）

应用显式区分**有工程/无工程**两种状态（无工程时进入欢迎页，而非隐式空工程）。无工程时主界面只有菜单栏（28px）+ 欢迎页填满剩余区域：轨道列表、工具栏、编排视图、插件浏览器、混音台、走带栏全部隐藏；菜单中仅依赖工程的项（Close/Save/Import/Export/Undo/Redo/Zoom）禁用。经欢迎页"新建工程"/"打开工程"或菜单 File > New/Open 进入有工程状态后恢复 §6.2 布局；Close Project（Ctrl+W）回到本状态。视觉细则见 §8.7。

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

> 侧面板（轨道列表/插件浏览器）的拖拽手柄透明不自绘——面板间分隔由两侧面板自身边界（1px `--divider`）表达，鼠标左右调整指针为唯一提示；轨道列表宽度可拖拽，因为分级显示轨道头（§6.4）需要宽度自由度。

### 6.4 Track Panel 内部

- 面板头：30px（与标尺同高），"TRACKS" 等宽 14px SemiBold 次要色 + 底部 1px 分割线
- 行高与 Arrangement View 的 lane 高度对齐（动态 36-320px，**逐轨道可不同**），垂直滚动同步（滚动变化即时重排，其余变化 30Hz 轮询兜底）
- 水平滚动固定不动（frozen column）
- **滚轮转发**（`TrackPanel::mouseWheelMove`）：轨道头区域（行背景/名称/M-S 按钮处——自动化下拉框上滚轮仍为下拉框自身行为）的滚轮事件转发给编排视图，与 lane 区域行为一致：普通滚轮垂直滚动（每格 120px）、Shift=横向平移、Ctrl=水平缩放、Ctrl+Shift=轨道高度缩放（锚定光标所在 lane；水平缩放无 x 坐标，锚点取编排视图自身的播放头/视图中心）
- 左缘轨道色条：可见 8px，点击区域 20px
- **行内分级显示轨道头**（控件自上而下堆叠，行间距 8px；统一左对齐、起点色条区右 4px）——轨道高度变小时控件按级隐藏、**永不重叠**；轨道名称永远存在，最低行高 = 名称行 36px：
  - 名称行 36px（12px 上边距 + 24px 文本框）：轨道名 16px Bold（双击改名）——**永远显示**；名称前为**轨道类型图标凹槽**（§7.5：24×24 圆角凹陷方块 + 20px 图标，占满文本框高度——图标与名称共用同一垂直中线），图标与名称间距 8px
  - M/S 行 24px：M、S toggle 32×24px（§5.2 规格）左对齐、按钮间距 8px——与混音台同构、同源（操作与显示均绑定同一引擎 mute/solo，30Hz 投影同步，任一入口改动两边联动；**S 按钮显示有效独奏状态**——自身独奏标志 + 沿路由链的独奏传播，被独奏轨的输出链编组轨灯同步点亮）；**FX 轨的 S 按钮禁用**（FX 轨不可手动独奏——其输入全部来自其他轨道的发送，独奏会静音其来源而失去信号；禁用只拦点击，按钮仍显示有效独奏状态：发送源独奏时 FX 轨 S 灯跟随点亮，见 §5.9 SendSlot 空白处拖放）；**行高 < 68px 时隐藏**（由混音台控制）。**audio 轨在 S 按钮后追加工作模式切换按钮**（`UiHelpers::TrackModeButton`，32×24px、同 §5.2 尺寸与 8px 间距）：双圆环 = 立体声、单圆环 = 单声道（空心 2px 圆环，常态 `--text-secondary`、悬停/按下 `--accent`），点击切换轨道工作模式（一个撤销动作）；**group/FX/midi 轨不显示该按钮**（恒立体声总线，见 ../ControlAPI/ControlApi.md §6.4）。模式按钮状态是引擎状态的 30Hz 投影（同 M/S）——混音台、RPC、撤销/重做改模式后按钮即时跟随。**拖入音频新建的轨道按文件声道数定模式**（单声道文件 → mono 轨，其余 → 立体声轨，见 §6.5 拖放导入）；右键菜单新建的轨道默认立体声
  - 组合行 24px：自动化下拉框通栏（24px 高，左对齐）+ 右侧 24×22px "+" 加号按钮（8px 右边距；点击弹自动化参数选择器，替代原 Add Automation 文字按钮）；**行高 < 100px 时隐藏**（选中曲线仍在编排视图显示）
- **逐轨道高度与 border 拖拽**：行间 border 为行上下缘各 4px 命中区（透明不自绘、鼠标上下调整指针为唯一提示，与面板宽度拖拽手柄同手法）——拖住拖拽调整高度：拖下缘调整本轨高度、拖上缘调整上方轨道高度，范围 36-320px；**被拖轨在多选中时，border 拖拽以同一 delta 同步调整全部选中轨高度**（拖拽起点各轨记录自身高度、单次 lane 高度重建提交）；Ctrl+Shift+滚轮 = 统一基高缩放（保留单轨相对比例），zoom-to-fit = 全部统一（清空单轨调整）；编排视图左下角预设下拉框同 zoom-to-fit 语义（绝对高度、清空单轨调整，选项见 §6.5）。单轨高度随工程持久化进 `.mxp`（基高 + 各轨有效高度，见 ../App/ProjectFileFormat.md §2/§4，经 `ProjectManager` 视图状态回调）——**不进撤销栈**（撤销/重做不改变轨道高度与缩放）
- 行背景：`--bg-panel`；选中行（多选时全部选中行同规格）`--accent-muted` 填充；静音行黑 30% 压暗；行底 1px `--divider`
- **行点击选择**：点击行任意位置（色条点击区除外）选中该轨，**Ctrl+点击在选中/未选中间切换该轨的多选成员**（选择集合由编排视图持有、经 30Hz 回投，见 §8.2 选择同步；Ctrl 点击不触发拖拽重排），选择与混音台/编排视图车道双向同步（`onTrackClicked` → 编排视图 `clickTrack`，30Hz 回投，见 §8.2 选择同步）；双击名称区改名
- **行拖拽重排**（`TrackRow` 拖拽 → `Engine::moveTrack`）：行主体（色条点击区与上下 4px 高度拖拽区除外）左键按下后垂直拖动超过 6px 进入重排模式——拖拽行压暗，面板绘制跨行全宽的 accent 插入线指示落点（落点 = 光标与其余行中心线的相对位置，拖回原槽位不产生任何变更）；松手即提交：引擎一次拓扑更新（轨道指针存活、无延迟回收，图按连接拓扑排序不受向量顺序影响），撤销栈记录、随 `.mxp` 以文档顺序持久化；提交后轨道列表/编排视图 lane/混音台条经 30Hz 同步重建。拖动期间行保持与 lane 对齐（不预演移动）
- **空白处右键 = 添加音轨菜单**（`TrackPanel::mouseDown`）：面板背景任意空白处（含面板头）右键弹出 **Add Audio Track / Add Group Track / Add FX Track**，选择后新建对应类型轨道并选中；行内及其子控件各自处理自己的点击，不触发该菜单。菜单内容与轨道创建逻辑**共用一处定义**（`UiHelpers::showAddTrackMenu`，内含 `addTrackMenuItems`/`createTrackFromMenuResult`）——与混音台空白处菜单（§6.6）及行右键菜单同源，各入口不可能分叉
- **行右键菜单**（`TrackRow::mouseDown`）：**Delete Track** / **Delete Automation Curves...**，下方分割线后追加共享的 **Add Audio Track / Add Group Track / Add FX Track**——菜单整体共用 `UiHelpers::showTrackContextMenu`（内含 `addTrackMenuItems`/`createTrackFromMenuResult` 与删除/曲线删除窗口逻辑，与混音台通道条菜单同源，见 §6.6）；选择添加项后新建对应类型轨道并**插入被右键轨的下方**（右键轨的 id 作为插入锚点，空白处菜单则为默认末端追加）且选中，删除与创建集中在同一菜单。**右键落在多选集合内时删除项变为 "Delete N Tracks"**——一次撤销动作删除全部选中轨；右键未选中轨则先把选择折叠到该轨再弹菜单

### 6.5 Arrangement View 内部

| 元素 | 宽度 | 高度 | 缩放行为 |
|------|------|------|----------|
| 标尺 | 拉伸填满 | 固定 30px | — |
| Lane 区域 | 拉伸填满 | 按 lane 高度 × 轨道数 | 垂直滚动 |
| 横向滚动条 | 拉伸填满（x 从 356 起：全局 M/S 区 88 + 预设下拉 88 + Zoom 滑块 180） | 固定 14px | 底部缩放条最右侧，横跨全宽 |
| 纵向滚动条 | 固定 14px | 拉伸填满（y 从 34+100 起） | — |
| Zoom 横向滑块 | 固定 180px | 固定 28px | 预设下拉框右侧 |
| Height 纵向滑块 | 固定 28px | 固定 100px | 右上角固定；**波形显示高度缩放**（纵轴 1x–4x，1x = 原始大小） |
| 轨道高度预设下拉框 | 固定 88px | 22px（28px 条内垂直居中） | 全局 M/S 按钮右侧（取代原 "Zoom" 标签区） |
| 全局 M/S 按钮 | M、S 各 32×24px（§5.2）、间距 8px、左边距 8px | 固定 24px | 底部缩放条最左侧（轨道列表下方） |
| "Height" 标签区 | 28px | 固定 34px | 右上角（文字旋转 90°） |

Lane 高度范围 36-320px（统一基高，逐轨道高度经轨道列表 border 拖拽调整，见 §6.4）；缩放范围 **1 采样/像素（采样级）～ 工程末端 + 1 分钟尾部正好铺满视口**（动态上限 = 时间轴末端 ÷ 视口宽度，随工程时长与窗口宽度变化；缩放滑块 0% = 采样级、100% = 恰好铺满整个工程时长 + 1 分钟尾部，滚轮/菜单缩放同样钳制在该范围内）。**时间轴显示范围 = 工程末端（时长或片段末取大）+ 1 分钟尾部**（`Engine::timelineTailSeconds`）；**播放到达该范围末端自动停止**（见 ../Audio/AGENTS.md §3.7；播放头冻结在末端，不越过可见区域）。**缩放中心规则**：**缩放滑块与菜单 Zoom In/Out 以播放头（走带位置）为缩放中心**——缩放时播放头所在时间点固定在屏幕原处；**播放头不在当前可视范围内时以编排视图水平中心为缩放中心**。滚轮缩放（Ctrl+滚轮）保持以鼠标位置为中心（指针即用户指定的锚点）。缩放尺度（采样点/像素）与轨道高度随工程持久化进 `.mxp`（见 ../App/ProjectFileFormat.md §2/§4）；工程打开时恢复缩放尺度并把视图居中于恢复后的播放头位置。**底部缩放条横跨整窗宽度**（位于轨道列表/编排视图/插件浏览器下方、混音台之上，实现为独立组件 `ArrangementBottomBar`）：最左侧为**全局 M/S 总开关**（M、S 各 32×24px、间距与左边距 8px——挂起/恢复当前静音/独奏状态：有轨道处于静音/独奏时点亮，点击记住受影响轨道集合并全部清除（状态挂起——整台恢复可听），再次点击恢复该集合；一次点击 = 一个撤销动作；与轨道头 M/S 按钮同源同规格 §5.2，30Hz 引擎投影，RPC/自动化改动即时反映；独奏判定用有效独奏态，与轨道头 S 按钮一致），其后依次为轨道高度预设下拉框、Zoom 横向滑块与横向滚动条。左下角**轨道高度预设下拉框**一键切换绝对统一高度（清空单轨调整）：Min 36px / Small 80px / Medium 112px / Large 208px / Max 320px——Small/Medium 在 M/S 行（≥68px）与自动化行（≥100px）出现高度上各加 12px（`space3`，与名称行上边距一致）保留底边距，控件不贴下边缘；下拉项跟随当前基高选中最近预设（30Hz 同步）。右侧 **Height 纵向滑块**调整**波形显示高度**：波形在片段内绕中心纵轴放大（1x = 原始大小，4x 最大），超出片段上下边界时裁剪——仅缩放波形显示，不影响 lane 高度与片段几何；轨道高度统一缩放经 Ctrl+Shift+滚轮（§6.4）与预设下拉框。

### 6.6 Mixer Panel 内部

| 元素 | 宽度 | 高度 | 缩放行为 |
|------|------|------|----------|
| Track Strip | 固定 **94px** | 拉伸填满 | 不拉伸，左侧排列；**超出面板宽度时水平滚动**（滚动区 = 面板宽 − master 槽，滚动条 8px 仅超出时显示，滚轮/滚动条滚动），未占满时右侧留白 |
| Master Strip | 固定 94px | 拉伸填满 | **右侧固定**（在滚动区之外，永远可见） |

**通道水平滚动**：轨道条装在水平 `Viewport` 中（`MixerPanel::stripsViewport` → `stripsContainer` → 各 TrackStrip）；容器宽度 = 可视宽与 `条数×94` 的较大者（超出即出现滚动条，容器高度预留滚动条行，条不被裁底）。通道条间分隔线由容器绘制（`StripsContainer::paint`，规则同上）；与 master 的分界线在**滚动内容到达滚动区右缘时**绘制（条少或滚动到底），滚动中途不画。
| Insert 区域 | 拉伸填满 | 可拖拽分配 | 上分割条 |
| Send 区域 | 拉伸填满 | 可拖拽分配 | 中分割条 |
| Fader 区域 | 拉伸填满 | 剩余空间（最小 130px） | 下方 |
| **电平表列** | 固定 **12px**（`--mixer-meter-w`） | 随推子区（"高度与推子相仿"） | **推子左侧**：距条左缘 10px（4px 区边距 + 6px `mixerMeterLeftGap`）后起 12px 列，与推子等高；**立体声轨左右均分为两条紧贴**（各 6px、无间隙——两声道电平贴在一起，见 §8.2），单声道轨单条（取两声道较大值） |
| Master POST 区域 | 拉伸填满 | 可拖拽分配 | **与普通通道 Send 区同位**：位于 Insert 区之下、M/S 之上，前后各一条分割条（insert 分割条在 pre/post 间互分；post 分割条在 post 与推子间互分） |
| **通道条间分隔线** | 1px | `--divider` | **相邻通道条之间**：条间 4px 空隙居中 1px 竖线（自条顶 24px 下至条底），空白区（轨道少、条未排满）不画 |

**面板标题行**：顶部 **24px**——左侧 "MIXER"（等宽 14px Bold、`--text-secondary`）+ 底部 1px `--divider` 分隔线；**右侧无背景按钮对**（20×20、右对齐、间距 4px，常态 `--text-secondary`、悬停/按下 `--accent`，无背景）——最右为**关闭按钮**（`MixerPanel::CloseButton`：X 形两条 45° 对角线、1.5px 描边，悬停提示 "Hide Mixer"）——点击隐藏混音台（与走带栏混音台开关同路径，§6.9）；其左为**弹出按钮**（`MixerPanel::UndockButton`：右上箭头 ↗ 1.5px 描边、悬停提示 "Undock Mixer"）——点击把混音台弹出为浮动窗口（§5.13c）；浮动期间两按钮隐藏（窗口标题栏已有停靠/关闭按钮）。

**空白处右键 = 添加音轨菜单**（`MixerPanel::mouseDown`）：**轨道条区未排满的留白**（strips 容器空白处，经 `stripsContainer.addMouseListener(this, false)` 转发——JUCE 鼠标事件只送达最深命中组件，不向父链冒泡）右键弹出 **Add Audio Track / Add Group Track / Add FX Track**，选择后新建对应类型轨道并立即重建条（30Hz 同步亦会捕捉新轨）；**面板标题行与轨道条内均不触发**——标题行无处理器、各条及其子控件处理自己的点击。菜单内容与轨道创建逻辑**共用一处定义**（`UiHelpers::showAddTrackMenu`，内含 `addTrackMenuItems`/`createTrackFromMenuResult`）——与轨道列表空白处菜单（§6.4）及行/通道条菜单同源。

**通道条空白处左键 = 选择轨道**（`TrackStrip::mouseDown`）：轨道条自身空白区域（分段标签行文字区、电平表列、条内边距、名称区等未被控件覆盖处——控件及其子组件各自处理自己的点击，**不转发**控件事件）左键选中该轨，**Ctrl+点击在选中/未选中间切换该轨的多选成员**，选择经 `onTrackClicked` 双向同步到轨道列表行与编排视图车道（编排视图为源头，30Hz 回投，§8.2）；**master 条不可选**（无对应车道/行）。选中后该轨在编排视图/轨道列表因滚动不可见时，其 scroller 跳转显示（§8.2 选择同步）。

**通道条空白处右键 = 轨道菜单**（`TrackStrip::mouseDown`）：同样空白区域右键弹出与轨道列表行右键菜单**完全一致**的菜单：**Delete Track** / **Delete Automation Curves...** + 分割线 + **Add Audio Track / Add Group Track / Add FX Track**——整体共用 `UiHelpers::showTrackContextMenu`（与 §6.4 行菜单同源，两处不可能分叉）；新建轨道**插入被右键条所在轨的下方**；删除/新建后条由 30Hz 同步重建。**右键落在多选集合内时删除项变为 "Delete N Tracks"**（一次撤销动作删除全部选中轨；右键未选中条则先把选择折叠到该轨再弹菜单）。**master 条无此菜单**（master 不可删除）。**推子与声像滑块对右键无响应**（`RightClickSafeSlider`）：JUCE 滑块默认任何按键按下都会跳值到光标处，紧邻右键菜单极易误触，故右键直接忽略。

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
M/S 按钮行 28px（M、S 各占 1/3、工作模式按钮占余下 1/3——仅 audio 轨显示，group/FX/midi 轨 M/S 各占半宽；按钮 24px 高，模式按钮同 §6.4 TrackModeButton）
Pan 滑杆 22px
Pan 示数行 20px（等宽 13px `--text-secondary`，双击编辑，见 §5.4b/§8.2）
电平表列 12px | 推子 + 推子示数（推子行程占剩余空间、底部 20px 示数，行程最小 130px；推子样式见 §8.2）
2px
轨道类型图标行 16px（图标水平居中，§7.5：轨道色、静音用 muted 变体；下方 4px 底部边距）
4px
名称区 24px（轨道色背景 + 白字 14px Bold）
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
Pan 示数行 20px
电平表列 12px | 推子 + 推子示数（推子行程占剩余空间、底部 20px 示数，行程最小 130px）
2px
轨道类型图标行 16px（图标水平居中，§7.5：accent 色——master 为 Group 型轨道，显示组图标；下方 4px 底部边距）
4px
名称区 24px（accent 背景 + textOnAccent 白字 14px Bold，"Master" 不可改名）
```

- 高度预算分配：推子保底 → pan/mutes/标签/分割条/两条示数行固定 → insert/send 列表分剩余（send 默认 ≤2 行，insert 取余）；**普通条与 Master 条共用同一预算函数与面板级用户值**（`userInsertH`/`userFaderH`，`MixerPanel::computeStripHeightBudget`）——拖动任意一条的分割条，全部通道同步重排（Master 的 pre/post 列表分别扮演 insert/send 的角色）
- 分割条拖拽：insert 分割条在 insert/send 之间互分；send 分割条在 send 与推子之间互分；用户值存于面板级（`userInsertH`/`userFaderH`），strip 重建后保持
- **Insert 插槽拖拽重排**（`InsertSlot` 拖拽 → `Engine::reorderPluginOnTrack`/`reorderPostFaderPluginOnTrack`）：规则与提交语义同 §5.9（压暗 + accent 插入线 + 超阈值松手提交）；**拖拽状态归属各列表容器**（`InsertSlotList`），插入线只出现在被拖的列表（普通条 INSERT / master PRE / master POST 各自独立）；普通条与 master 同规则
- Master 的 M/S/Pan/推子/插槽全部由 master 轨道（`Engine::masterTrackId` = -1，Group 型轨道）承载——与普通轨完全同构，30Hz 从引擎状态投影同步；POST-FADER 插槽操作推子后效果链（引擎图内位于 `TrackBaseNode` 之后）

### 6.7 Plugin Browser 内部

| 元素 | 宽度 | 高度 | 缩放行为 |
|------|------|------|----------|
| 搜索框 | 拉伸填满（左右 8px 留白） | 24px | 顶部 |
| Tab 栏 | 拉伸填满（左右 8px 留白） | 28px | 搜索框下方，3 个等宽分段连成一体（无间距） |
| TreeView | 拉伸填满 | 拉伸填满 | 垂直滚动 |

### 6.8 Tool Bar 内部（JUCE 标准工具栏体系）

**容器 + 模块模型**：工具栏基于 JUCE `juce::Toolbar` 标准体系（而非自研组件——按功能模块划分、可拖动、可单独隐藏/显示，JUCE 原生具备全部所需行为）——模块经 `ToolBarFactory`（`juce::ToolbarItemFactory` 子类，`src/UI/Common/`）按 itemId 注册（`getAllToolbarItemIds`/`getDefaultItemSet`/`createItem`）；模块是 `ToolbarItemComponent` 子类（`isBeingUsedAsAButton = false`，模块整体不是按钮，内部控件各自交互）。模块的**拖拽重排 / 单独显示隐藏 / 恢复默认**经 JUCE 内置定制对话框提供（`Toolbar::showCustomisationDialog`，工具栏上右键触发）；布局持久化可经 `Toolbar::toString()`/`restoreFromString()`。

单行、左对齐，总高 36px（`toolBarHeight`），控件 24px 高、垂直居中（上下各 6px 边距）。模块总宽 = 内部控件宽 + 组间距 24px（`--space-6`）之和（JUCE Toolbar item 为无间距相邻布局）。**模块之间以竖线分隔**（自绘 `ToolbarModuleSeparator` toolbar item：8px 宽、**1px 竖线**（`--border-default`，比 `--divider` 更亮、在面板底上清晰可读）、竖线垂直居中于控件 24px 高度区（上下各 6px）、与相邻控件各留约 4px 边距；分隔条作为普通 toolbar item 参与布局，定制对话框中可拖拽/移除。不使用 JUCE 内置 `separatorBarId`——其亚像素宽度竖线在面板底上几乎不可见）。

**文字与按钮一律左对齐**（模块内容从左端排列、无居中/右对齐）；**标签宽度随文字内容自适应**（文字自然宽度 + 标签边框，非固定宽度）——翻译文本在不同语言下长度不同，按内容定宽保证换语言时布局紧凑、无空隙、不截断，控件位置随语言自然变化。

当前模块——**时间轴设置**（`TimeAxisModule`，`src/UI/Common/TimeAxisModule.h/cpp`；30Hz Timer 轮询引擎拍号、Follow 与编排视图时基状态，控件是引擎/视图状态的投影；语言切换后经 `refreshTexts` 重算模块宽度并请求工具栏重排）：

- Timebase：标签（内容自适应宽度）+ 下拉 64px（**Bars / Time**——编排视图标尺的固定时基，切换即改标尺显示，见 §8.1）
- Time Sig：标签（内容自适应宽度）+ 分子下拉 40px + "/"（内容自适应宽度）+ 分母下拉 40px
- Snap Precision：标签（内容自适应宽度）+ 精度下拉 84px（**1/16 / 1/8 / 1/4 / 1/2 / Bar**，无 "None" 项——关闭吸附由方式下拉全不勾选提供）
- Snap Mode：标签（内容自适应宽度）+ **多选下拉**（组间距 `--space-6`，宽度随所选文本自适应——文本 = 已启用方式名逗号连接，全不选显示 "Off"）；弹出菜单两项 **Grid Lines / Audio Clips** 带勾选标记，点击某项切换其勾选并**保持弹出**（可连续多选，框外点击/Esc 关闭）——Grid Lines = 按精度吸附小节/节拍线，Audio Clips = 吸附全部片段起始/结束位置（8px 容差），两方式均关闭 = 无吸附
- Follow：图示按钮 `→|`（右向箭头 + 竖线，画布 11×12 填充），**24×24px 方形 toggle**（激活 `--accent`、`--text-on-accent`），悬停提示 "Follow Playhead"

**鼠标工具**（`ToolModule`，`src/UI/Common/ClipToolbarModule.h/cpp`）——**Select / Pan / Split Tool** 三个 **24×24px 方形互斥 toggle 按钮**（4px 间距，总宽 80px；图标源件 normal.svg/pan.svg，Split Tool 复用剪刀 cut.svg；悬停提示 "Select Tool"/"Pan Tool"/"Split Tool"）。激活态 `--accent` 底 + `--text-on-accent`；当前工具是编排视图状态的 **30Hz 投影**（三键互斥高亮），点击经 MainContent 写入 `ArrangementView::Tool`。工具语义（见 §8.1）：**Select = 默认交互**（选择/拖动/框选/菜单）；**Pan（漫游）= 标尺下方任意处左键拖拽二维平移视图**（水平 + 垂直滚动，手掌光标；ruler 保留跳转/循环交互，片段不参与任何交互——无选择/无拖动/无右键菜单）；**Split Tool = 左键点击片段在点击处分割**（受 Snap 吸附，一次撤销动作；不改变选择，右键仍走正常菜单）；**Split Tool 激活时编排视图跟随鼠标显示黄色分割预览线**（§8.1，标尺下方，受同一 Snap 影响——指示实际分割落点）。

**片段处理**（`ClipProcessModule`，同文件）——**Normalize / Reverse / Time Stretch / Pitch Shift / Crossfade** 五个同规格图标按钮（源件 normalize/reverse/stretch/pitch/crossfade.svg；悬停提示 "Normalize..."/"Reverse"/"Time Stretch..."/"Pitch Shift..."/"Create Crossfade"）。**Reverse 为 toggle**（主选中已反向时高亮）；无选中时全部禁用，**Crossfade 仅主选中片段同轨存在重叠片段时可用**；Normalize/Stretch/Pitch Shift 点击弹数值框（复用值编辑器，作用于整个多选，一次撤销动作）。模块总宽 136px（5×24 + 4×4）。

操作语义：作用于**整个多选集合**（与右键菜单一致），参数类操作批量应用、一个撤销动作；Reverse toggle 状态以主选中片段为准（30Hz 投影，RPC/撤销改状态后按钮即时跟随）。

新模块接入：在 `ToolBarFactory::ItemIds` 注册 ID → `createItem` 补分支 → 模块为 `ToolbarItemComponent` 子类（宽度经 `getToolbarItemSizes` 返回，内容布局在 `contentAreaChanged` 中实现）；需要模块间竖线时在 `getAllToolbarItemIds`/`getDefaultItemSet` 中插入 `moduleSeparator`。

### 6.9 Transport Bar 内部

单行，总高 52px，播放控制组整体水平居中；组间距 24px（`--space-6`）、控件间距 8px（`--space-2`）：

- Play/Pause/Stop/Loop：**纯图形方形按钮 32×32px**（无文字；图标画布 10×12，按按钮高度 50% 等比缩放居中，Loop 环形箭头描边随缩放），Loop 为 toggle（激活 `--accent`）；悬停提示功能名。**Loop 按钮仅在存在有效循环范围（`loopEnd > loopStart`）时可用**——创建范围后激活、无范围时禁用（surface 底 + `--text-tertiary` 图标）；点击切换 loop 激活状态（播放是否受范围限制，**不清除范围**）
- BPM 组：标签 40px + BpmSpinBox 78px（§5.11，28px 高垂直居中）
- 位置显示：右侧 160px、等宽 18px Bold、右对齐、可双击编辑
- **面板开关**（右缘固定，距右边 8px、两钮间距 8px；与居中播放组互不重叠）：混音台（下边栏）与插件浏览器（右边栏）各一个 **32×32px 方形 toggle**（与播放按钮同尺寸同状态样式）；图标为**矩形 + 按停靠边填充条**的矢量形（§7.1：混音台 = 矩形框 + 底部填充条，浏览器 = 矩形框 + 右侧填充条）；**面板打开 = 按钮激活高亮（`--accent`），关闭 = 常态**（图标色随状态：常态 `--text-primary`、激活 `--text-on-accent`）；悬停提示 "Show Mixer" / "Show Plugin Browser"。可见性为 UI 偏好（非工程状态）：面板隐藏时其区域归编排视图、宽度/高度记忆，重新打开恢复；跨工程开/关保留。隐藏混音台也可经混音台标题行关闭按钮（§6.6）触发——两处同一条路径（`MainContent::setMixerVisible`），开关按钮状态始终投影一致

走带栏视觉区分：底色 `transportBarColour`（`panelColour` 微亮 8%）+ 上下 1px `--border-default` 边框

---

## 7. 图标与矢量元素

所有图标使用 JUCE `Path` 自绘矢量图，**不引入外部位图资源**（唯一例外见 §7.4）。

图标素材以 **SVG 或 iconfont** 形式由设计侧交付，**转译为 JUCE `Path` 代码入库，运行时不加载矢量文件**——矢量代码天然适配任意 DPI、无运行时解析与逐尺寸光栅化开销，颜色由主题 token 现场决定，体积最小。交付约定：

| 素材格式 | 转译方式 | 素材要求 |
|------|------|------|
| SVG | 直接转译：path/rect/circle/ellipse/polygon 及 transform 逐一改写为 `Path` 调用；path 数据可用仓库工具 **`tools/svg2juce.py`** 自动生成（支持相对坐标、S/T 平滑反射与 arc 圆心参数化转 `addCentredArc`，自动跳过 Tabler 的 viewBox 矩形），输出人工核对后嵌入 Path 构建函数 | 扁平几何化；不依赖渐变/阴影/模糊（复杂效果转译时简化成平面形状）；无文字元素（如有需导出时转曲） |
| iconfont | 用 fontTools 提取字形轮廓 → 同 SVG 转译路线 | 提供字体文件 + 图标名称/Unicode 清单，或逐图标导出 SVG |

> **SVG 转译工具**：`tools/svg2juce.py`（Python 3、无第三方依赖，不入构建）。用法：`python tools/svg2juce.py icon.svg [...]`，输出 24×24 画布坐标的 `Path` 构建语句（变量名统一为 `p`，嵌入目标函数时按现场改名）。素材放入 `src/Assets/svg_icon/` 作为源件入库。

颜色不在素材中定义——绘制时由主题 token 决定（各小节注明具体 token）；图标规格（画布尺寸、视觉占比、描边基准）在各小节定义。

### 7.1 Transport 图标（`TransportBar::TransportButton`，绘制在 10×12 画布）

| 图标 | 描述 | Path 构造 |
|------|------|-----------|
| Play | 右向三角 ▶ | `addTriangle(0,0, 10,6, 0,12)`（填充） |
| Pause | 双竖线 ⏸ | `addRectangle(0,0,3,12)` + `addRectangle(7,0,3,12)`（填充） |
| Stop | 方块 ■ | `addRectangle(0,0,10,10)`（填充） |
| Loop | 环形箭头 ↻ | `addArc(1,1,10,10, -π/2, π)`（1.5px 描边）+ `addTriangle(1,4, 1,8, 4,6)`（填充，指向缺口） |
| Mixer（面板开关） | 矩形 + 底部填充条（下边栏停靠） | 12×12 画布：矩形框 `addRectangle(1,1,10,10)`（1.5px 描边）+ 底部条 `addRectangle(1,7,10,4)`（填充） |
| Browser（面板开关） | 矩形 + 右侧填充条（右边栏停靠） | 12×12 画布：矩形框 `addRectangle(1,1,10,10)`（1.5px 描边）+ 右条 `addRectangle(8,1,4,10)`（填充） |

按钮为**纯图形方形按钮**（无文字，32×32px）；图标颜色跟随按钮状态（常态 `--text-primary`、激活 `--text-on-accent`）。Mixer/Browser 图标为面板开关按钮（§6.9）专用：矩形框描边宽度随缩放（1.5 基准），填充条按停靠边定位——混音台停靠底部、浏览器停靠右侧。

### 7.2 控件图标

| 图标 | 描述 | 说明 |
|------|------|------|
| Chevron Down | 下拉箭头 ▾ | 6×4px，1.5px 描边，`--text-secondary`（ComboBox 右侧 10px 区；BpmSpinBox 上下箭头同构，见 §5.11） |
| Follow | 播放头跟随 →\| | 右向箭头 + 竖线（画布 11×12 填充），关闭 `--text-secondary` / 开启 `--text-on-accent`（ToolBar 方形 toggle 按钮） |
| Plus | 添加 + | 等宽 14px 文字，`--text-secondary`；悬停 `--bg-hover` 底 + `--text-primary`（混音台区域 "+" 16×16px） |
| Bypass | 旁路开关 | 6px LED 圆点（插槽内，§5.9）：绿 `--state-success` = 启用、灰 `--text-tertiary` = 旁路；发送条目复用同一圆点作开关（§5.9，绿 = 发送启用） |
| Tree Disclosure | 展开/折叠三角 | **6×6px 填充三角**、`--text-secondary`（悬停 `--text-primary`），绘制在 `MixotypeLookAndFeel::drawTreeviewPlusMinusBox`——折叠向右、展开向下，居中于缩进区（不随缩进区尺寸放大） |

### 7.3 文字型图标

M（静音）、S（独奏）、Add Automation 均为文字按钮，无位图。

### 7.4 产品图标（位图资源，非 Path 矢量）

产品图标为**自产位图资源** `src/Assets/logo.png`（1024×1024、深色底方图：M 标识 + "Mixotype" 字标 + 副标语），不满足本节"Path 自绘"约定，属唯一例外。**双通道分发**：

- **exe 平台图标**：CMake `juce_add_gui_app` 的 `ICON_BIG` 在**配置期**从该 PNG 生成平台图标——Windows `icon.ico` 嵌入 exe（任务栏/原生标题栏/资源管理器自动显示）、macOS `.icns`、iOS xcassets；跨平台构建无需额外素材。
- **UI 绘制副本**：构建时 `POST_BUILD` 拷贝到运行目录（与字体同模式，§3.1），`MixotypeLookAndFeel::getAppIcon()` 惰性读取并缓存，缺失时跳过绘制并记日志。用于 ChromeWindow 标题栏（§5.13）与欢迎页（§8.7）。**绘制用预缩放缓存变体 `getAppIcon(size)`**：按目标边长渐进式减半缩放（每步面积平均、无混叠）后高质量（bicubic）收尾，按尺寸缓存；绘制为 1:1 blit，避免渲染器对 1024px 原图做单次大幅缩小产生的锯齿。

**双通道而非二进制数据嵌入**（`juce_add_binary_data`）：平台图标配置期生成 + UI 运行目录文件，避免二进制数据嵌入拖慢每次构建。

### 7.5 轨道类型图标

Audio / Group / FX 三种可创建轨道类型（`Track::Type`）各配一个 **Path 自绘图标**，用于轨道列表行（§6.4）与混音台条（§6.6）区分轨道类型；master 条为 Group 型轨道（`Engine::masterTrackId`），显示组图标。**MIDI 型暂无素材且 UI 不可创建，不绘制**。素材源件为 `src/Assets/svg_icon/` 下三个 SVG（Tabler outline 风格：24×24 画布、2px 描边、圆头圆角），经本节交付约定转译为 JUCE `Path` 入库（`UiHelpers::trackTypePath`）；绘制统一走 `UiHelpers::drawTrackTypeIcon`——以调用方设置的绘制色描边、圆头圆角，**描边宽度随目标尺寸等比缩放**（2/24）。颜色不烘在素材中，绘制时取主题 token：

| 图标 | 类型 | 素材（SVG） | Path 构造 |
|------|------|------------|-----------|
| 正弦波 | Audio | `audio.svg`（wave-sine） | 开放路径：`startNewSubPath(21,12)` → 线段至 (19,12) → 三段 cubicTo 至 (2.978,12)，波峰波谷 ±8px（y 4/20） |
| 四角星（大星夹两小星） | FX | `fx.svg`（sparkles） | 三个闭合子路径，各由四条 `addCentredArc` 四分之一圆弧围成凹边星形（小星 r=2、大星 r=6） |
| 站点图（三圆角矩形 + 连接线） | Group | `group.svg`（sitemap） | 五个子路径：上下排三个圆角矩形（`addCentredArc` 角弧 r=2 + 线段）+ 横向连接线与竖向短接线 |

**使用位置**：

| 位置 | 尺寸/位置 | 颜色 |
|------|----------|------|
| 轨道列表行（§6.4） | **20px 图标 + 24×24 圆角凹陷方块**（`--bg-surface` 底 + 上缘 1px 黑 30% 内阴影 + 下缘 1px 白 7% 内高光，3px 圆角），占满名称文本框高度——图标与名称共用垂直中线，名称前 8px。**选中态**：凹槽仅微染 accent（`--bg-surface` 与 `--accent` 8% 插值，凹陷描边保留）；图标笔触改 `--accent` 普通高亮 | 图标 `--text-secondary`；选中态 `--accent` |
| 混音台条（§6.6） | 16px，名称区之上 4px 的 16px 图标行内、水平居中（图标底部边距 4px） | 轨道色（静音用 muted 变体）；master 为 `--accent` |

**后续新增/替换图标**：SVG 放入 `src/Assets/svg_icon/`，用 §7 的 `tools/svg2juce.py` 生成 path 代码，核对后补进 `UiHelpers` 对应 Path 函数（轨道类型进 `trackTypePath`，其他用途另建独立 Path，见 §7.5b），并同步更新本表与 §7 素材清单。

### 7.5b 图钉图标（`UiHelpers::pinPath`）

插件编辑器窗口标题栏图钉按钮（§5.13b）的图标。素材为 `src/Assets/svg_icon/pin.svg`（Tabler outline 风格 "pin"：24×24 画布、2px 描边），经 §7 约定转译为 JUCE `Path` 入库 `UiHelpers::pinPath`——**非轨道类型图标**，独立于 `trackTypePath`，绘制不经过 `drawTrackTypeIcon`（调用方自行按图标尺寸等比缩放描边并描边绘制，与 §5.13b 按钮规格一致）：

| 图标 | 素材（SVG） | Path 构造 |
|------|------------|-----------|
| 斜向图钉（大头针：头部折线 + 针杆 + 针尖） | `pin.svg`（pin） | 三个开放子路径：`(15,4.5)` 起八段折线（头部 → 针杆 → 针尖，至 (19.5,9)）+ 针尖延伸 `(9,15)→(4.5,19.5)` + 头部顶线 `(14.5,4)→(20,9.5)` |

---

## 8. 面板级视觉细则

### 8.1 编排视图内容绘制

| 元素 | 规范 |
|------|------|
| 背景 | `--bg-base`；隔行 lane 白色 1.5% 微亮条（奇数 lane）；lane 底 1px `--divider` |
| 静音 lane | 黑 30% 压暗 |
| 竖网格线 | lane 区内**1px 竖线**，位置与标尺刻度完全一致（同源 tick 计算 `computeRulerTickPositions`，二者不会漂移）：**每小节第一根线**（小节线/时间刻度线）`--border-default` 为网格主层级（比拍线亮一级），拍线 `--border-subtle`；密度规则与标尺相同（拍宽 < 16px 隐藏拍线、小节宽 < 8px 隐藏未标号小节线，标号小节线 ≥ 40px 间距恒显示）；绘制在片段之下（片段覆盖处不可见），延续到末 lane 之下直至视口底（空工程为全区域） |
| 自动化编辑态 | 选中参数时片段进入"幽灵"态：填充降为 `--bg-surface` 60% 透明度暗灰（网格线仍透出）、不绘淡入淡出阴影，边框与波形（含片段标签）使用 `--text-secondary` 亮灰——包络线成为视觉焦点 |
| 片段 | 上下各缩进 4px、2px 圆角、填充 `colors.waveform` **75%**（轨道色派生，半透明——竖网格线在片段下方可见，波形线仍不透明）、边框白色 8%；选中态 2px `--accent` 边框（**多选片段全部同规格**）。**片段交互**：左键点击选中（Shift+点击切换成员进/出多选集合）、拖动移动（**多选时拖动任一选中片段 = 整组同偏移移动**，夹取不让任何片段移过时间轴起点；**吸附以片段左缘为基准**——左缘落在网格线/其他片段边缘上，多选时整组共享同一吸附偏移）、拖边缘修剪（单片段，**悬停边缘（±7px）显示左右调整光标**；修剪只在源内容范围内进行：右缘不超过源音频末尾、左缘不越过源音频起点——完整长度片段无法继续拉长，左修剪后拖回可重新揭示已隐藏内容，与淡化手柄共用同一调整光标）、**拖上角淡化手柄**（淡入 = 淡入曲线终点、淡出 = 淡出曲线起点：手柄直角位于淡化曲线上端顶角，随淡化长度沿片段顶边滑动——淡化为零时落在片段左上/右上角；各画 10px 白色 45% 小三角，直角在曲线上端、指向片段内部；命中区为 14px 自曲线上端向内的方块，随手柄移动，悬停时 `--accent` 高亮 + 左右调整光标；手柄可从 0 拖出淡化，淡化长度钳制到片段半长，另一侧淡化保持不变，整个手势一个撤销动作）、右键弹出菜单（**Delete Clip** / **Duplicate** / **Copy** / **Cut** / **Paste**（剪贴板为空时禁用）/ **Split at Playhead** / **Split at Loop Points**（仅循环区与片段相交时显示）/ **Mute Clip**（已静音时显示 **Unmute Clip**；多选时 **Mute/Unmute N Clips**）/ **Reverse**（勾选显示当前状态）/ **Gain Adjustment**（增益调整开关，勾选显示当前状态：**开启** = 片段内出现增益自动化曲线（无点时播种一条平直 1.0 中线曲线，音量不变）、波形振幅随曲线缩放；**关闭** = 曲线隐藏、波形复原、音量不再随曲线变化，包络点保留、重新开启即恢复）/ Fades / **Fade Shape**（子菜单：Linear / Logarithmic / Exponential / Cosine，勾选当前形状，作用于片段两个淡化）/ **Normalize...**（数值输入目标 dBFS，默认 -1）/ **Create Crossfade**（同轨存在重叠片段时显示）/ **Time Stretch...**（数值输入伸缩倍率 0.25–4，变速不变调）/ **Pitch Shift...**（数值输入半音 -12..12，变调不变速）/ **Clear Envelope**（有增益包络时显示）；右键落在多选集合内时首项变为 **"Delete N Clips"** 一次撤销删除整组）、Delete/Backspace 删除（多选时整组一个撤销动作）、**Ctrl+E 分割**（播放头处，多选时作用于整个选择）、**Ctrl+C/X/V 复制/剪切/粘贴**（粘贴到播放头所在位置、目标为最后选中片段/轨道的轨道，多片段保持相对偏移；剪贴板为视图本地状态，不随工程持久化）、**框选**（空 lane 左键拖框：`--accent` 8% 填充 + 70% 边框的选择框，松开选中与框相交的全部片段（跨轨），替换现有片段选择；纯点击不拖框保持清空行为）、**磁吸**（两种吸附方式，可多选：**网格线**——按 Snap 精度吸附小节/节拍线；**音频块**——全部片段起始/结束位置在 8px 容差内参与吸附，取最近者；两方式均关闭 = 无吸附——拖拽/修剪/粘贴/导入/分割/标尺单击跳转共用）、**增益包络**（片段内 `--accent` 90% 1.5px 折线 + 6px 实心圆点，增益线性映射：0 = 片段底、2 = 顶、1 = 中线；**仅增益调整开启时绘制**（菜单 Gain Adjustment 开关）——开启时无点则播种平直 1.0 曲线；**编辑交互与轨道自动化曲线同构**：双击**仅在折线附近（±7px 容差）**加点（时间相对片段起点，**加点自动开启增益调整**；增益调整关闭时双击片段本体 = 开启并加点）、左键拖点调整（时间钳制在邻居点之间、不重排，**拖拽中旁显示数 tip**——同自动化点样式：`--bg-elevated` 底 + 1px `--border-default` 描边、等宽 13px `--text-secondary`）、右键控制点弹出**覆盖式文本框**（同重命名 overlay：Enter/失焦提交）键入示数（**dB 输入规则同混音台推子**：`-5.3`/`5dB`/`-inf` 等，越界夹取到 0–2、非法输入回退原值；一次编辑 = 一个撤销动作）、Delete/Backspace 删除悬停控制点（**删掉最后一个点自动关闭增益调整**）、悬停点 6px→8px 放大 + 亮化、菜单 Clear Envelope 清空并关闭；关闭增益调整时点保留但不绘制/不可交互/不发声）、Esc 清空。**静音片段**填充与波形降为 35% 透明度（与 lane 级轨道静音压暗同语义）；**反向片段**波形镜像显示（源末样本画在片段左端）；**淡化阴影**三角锚定片段**顶边**（增益 0 = 底部静音、满增益 = 顶部，淡化拖动活动端的斜边端点落在顶角、与手柄同侧），斜边按片段淡化形状绘制（线性直线 / 对数上凸 / 指数下凹 / 余弦 S 形，12 段 Path 采样） |
| 加载中片段（骨架） | 同片段样式（填充色块，**不绘波形**）；中心绘制**旋转弧形加载图标**（白色 85%、2px、250° 弧、18px 直径，随 30Hz 重绘旋转）。异步导入完成的瞬间换入真实数据与波形 |
| 波形 | 逐列竖线、`colors.waveformLine`（主色加饱和派生，不透明度 100%，见 §8.6）；高度可经右侧 Height 滑块纵轴缩放（1x–4x，见 §6.5）。**立体声片段（≥2 声道）上下均分为两个区域**（各取片段高度一半），上半区画 L 声道波形、下半区画 R 声道波形（各自声道独立 min/max，峰值缓存逐声道存储，见 `ClipPeaks`）；半区波形内缩 4px。**单声道片段画单条波形**（跨声道聚合 min/max，内缩 6px）。**显示只跟随片段自身的声道数——永远呈现原始音频**：切换轨道工作模式只改变播放时的格式转换（单声道轨把立体声片段 `(L+R)/2` 下混），不改变片段显示；单声道片段在立体声轨同样单条、立体声片段在单声道轨同样分两区（见 ../ControlAPI/ControlApi.md §6.4）。**波形振幅随淡化缩放**：淡入/淡出区域内逐列高度乘以该列淡化曲线增益（与阴影斜边同一曲线与形状，向片段边缘收拢至静音，与可听淡化一致；反向片段淡化仍锚定片段时间轴边缘）。**增益调整开启时波形振幅再乘该列增益包络值**（与引擎逐段斜坡同一插值，曲线低处波形收拢、高处展开，所见即所听）；关闭增益调整波形恢复原始振幅 |
| 标尺 | 面板底；**时基固定**——由工具栏 Timebase 下拉框（§6.8）在 Bars / Time 间选择，不随缩放自动切换，模式内做密度自适应。Bars 模式：小节数字等宽 14px 次要色 + 底部 12px `--text-tertiary` 主刻度；**标签降频**——小节间距 < 40px 时数字按 2 的幂步进（间距保持 ≥ 40px，永不重叠），未标数字的小节画 6px `--text-tertiary` 短刻度（小节间距 < 8px 时短刻度隐藏，避免糊成实块）；拍线 6px `--border-subtle`（拍宽 < 16px 时隐藏）。Time 模式：mm:ss 时间刻度，步进取 1/2/5×10ᵏ 系中使标签间距 ≥ ~80px 的最小档（1s 起，覆盖到 24h），同样式 |
| 标尺循环区 | 顶部 4px `--accent` 60% 条 + 两端 1px `--accent` 边界线；**loop 停用时整体换 `--text-tertiary` 灰色**（范围仍显示作参考，读作失效态） |
| Lane 循环区 | `--accent` 6% 填充 + 50% 边界线；**loop 停用时同标尺换 `--text-tertiary`** |
| 循环区交互 | 全部发生在**标尺**：单击 = 跳转播放头（受 Snap 吸附——与拖拽/分割同一 `snapTime`）、拖拽 = 新建循环区（创建后自动激活 loop）、**拖拽既有范围任一边界线 = 单独调整该边**（受 Snap 吸附，拖拽越过另一边时夹取为 1 采样不翻转；悬停边界线（±5px）显示左右调整光标）、右键 = 清除循环（停用 loop，范围保留） |
| 播放头 | **1px `--state-error`** + 顶部 9×8 三角帽（状态红，非主题色） |
| 分割预览线 | **Split Tool 激活时**（§6.8）标尺下方跟随鼠标的 **1px `--state-warning`** 竖线 + 顶部 9×8 三角帽（与播放头同构，警示黄区别于播放头红）；**位置 = 分割实际落点**——与分割动作共用同一 `snapTime`（网格线/音频块两种吸附方式），落点吸附时预览线同步跳变；鼠标在标尺上/离开视图时隐藏 |
| 自动化包络线 | 轨道色派生（`automationLine`，§8.6）80%、1.5px，**折线**（控制点间直线段；首末点外水平延伸）。**音量类参数**（轨道 `volume`、`send:<i>:volume`）**Y 轴为 dB 对数刻度**（与推子同一映射，见 §8.2）：0 dB 落在 lane 可用区 85% 处（顶端下 15%），越靠 0 dB 越精细；**其余参数**（pan/mute/插件参数/发送静音）**Y 轴线性**（值 0..1 直映射）。播放应用与显示一致：音量在 dB 刻度空间插值，其余线性插值（见 ../Audio/AGENTS.md §3.5） |
| 自动化点 | 6px 圆形、轨道色派生（`automationLine`，§8.6）填充 + 1px `--text-primary` 描边；悬停 8px、轨道色亮化 8% |
| 自动化基线（无点时） | 轨道色派生（`automationLine`，§8.6）35% 虚线（4-4 间距）；位于**参数当前值**处（推子/pan/插件参数/发送电平实时读取，换算见 ../Audio/AGENTS.md §3.5 的 `automationParamCurrentValue`）——音量类参数即当前增益的 dB 位置，其余参数即当前归一化值；**曲线初始值随当前设定，而非默认 0.5** |
| 自动化编辑交互 | 双击**仅在包络线附近**（点击位置到可见折线的屏幕距离 ≤7px，与点命中容差一致）添加控制点（点落在鼠标位置，不吸附网格）；无点时命中虚线基线同样添加——**首个控制点的值即参数当前值**（基线位置）；双击命中既有控制点不添加（该手势用于拖拽）。左键拖拽控制点移动（吸附网格）；**拖拽不能交换控制点顺序**——时间始终被夹在相邻点之间；**拖拽中控制点旁显示示数 tip**（工具提示样式：`--bg-elevated` 底 + 1px `--border-default` 描边，等宽 13px `--text-secondary` 居中）。右键控制点弹出**覆盖式文本框**（同重命名 overlay：Enter/失焦提交）键入示数，输入规则同混音台示数（§8.2，不区分大小写、忽略空格）：音量类参数接受 dB 值（`-5.3`/`5dB`/`-inf`）、pan 接受 `L`/`R`+数字/`C`/`0`、mute 接受 `On`/`Off`/`1`/`0`、其余参数接受 0-100 百分数（`%` 可选），越界夹取、非法输入回退原值；一次编辑 = 一个撤销动作（替换该点示数，不新增点）。Delete/Backspace 删除悬停控制点。**示数格式**：音量类参数 dB（同推子示数）、pan 同 pan 示数（`C`/`L34`/`R84`）、mute `On`/`Off`、其余参数百分数（`37%`） |
| 拖放预览 | 每个被拖文件一个**半透明骨架**（同片段几何：轨道色 45% 填充 + 白色虚线描边 + 顶部文件名标签），位置 = 实际落点（时间 = 鼠标 x 吸附后的网格点，轨道 = 鼠标 y 所在轨道及按序顺延的分轨）——**随鼠标实时移动**；落点超出轨道数时以 `--accent` 色显示在**将新建轨道**的位置；拖到编组轨上显示红色拒绝框（`--state-error` 18% 填充 + 1px 边框）。预览与实际导入共用同一落点解析 |
| 底部缩放条 | `--bg-panel` + 顶 1px `--divider`，**横跨整窗宽度**（轨道列表下方也覆盖，位于混音台之上）；最左侧为全局 M/S 总开关（§6.5），其后为轨道高度预设下拉框，无 "Zoom" 标签 |
| 右侧高度条 | `--bg-panel` + 左 1px `--divider`；"Height" 旋转 90° 等宽 12px 次要色 |

### 8.2 混音台视觉

| 元素 | 规范 |
|------|------|
| 面板头 | 24px，"MIXER" 等宽 12px SemiBold 次要色 + 底部 1px `--divider` |
| 通道条背景 | `--bg-panel`；**选中态**（选中轨道的条，多选时全部选中条同规格）：`--strip-selected` 背景（§2.2，panel 微亮 + 弱 accent 调色；**仅背景区分、不加边框**） |
| 选择同步 | **三处点击双向同步**：轨道列表行、编排视图车道、通道条空白处（§6.6）任一处左键选中轨道后，另两处立即/30Hz 跟随（编排视图 `clickTrack` 为唯一源头，MainContent 30Hz 回投轨道列表与混音台）。**多选**：Ctrl+点击任一处切换该轨进/出选择集合（集合 = 有序列表，最后点击者为主轨道；选择集合可被 Esc 清空）；多选下所有选中行/条按 §8.3/§6.6 规格同色高亮。**滚动跳转**：任一处选中后，另一处若因滚动未显示该轨，其 scroller 自动跳转到主轨道——编排视图垂直滚动到该轨 lane（§6.5），混音台水平滚动到该条；已在视口内则不移动（`clickTrack`/`setSelectedTracks`）。**master 条不可选**（无对应车道/行） |
| 名称区 | **条底部 24px**（轨道色背景，静音用 muted 变体）、白字 14px Bold——名称区在条底部（贴近推子，与硬件台和主流 DAW 一致；24px 与轨道列表名称文本框同高，见 §6.4）；名称区上方 4px 为**轨道类型图标行 16px**（§7.5：图标水平居中、轨道色、静音用 muted 变体；master 为 accent） |
| 分割条 | 4px `--bg-hover`；悬停 `--accent-muted` 35% |
| 峰值表 | **推子左侧列**（宽 12px、位置见 §6.6；1px 圆角、`--bg-surface` 底，高度随推子区）；**dB 对数刻度**（`peakToMeterLevel`，`GainConversions.h`）：0 dBFS = 条顶、-60 dBFS = 条底，**常用区段 0~-30 dBFS 占顶部 75%**，**顶部 20% 覆盖 0~-12 dBFS**（参考点 -6/-12/-30 dBFS 位于 0.90/0.80/0.25）——大响度素材的窗口 RMS 电平（一般低于峰值 8~10 dB）仍能进入顶部区；**检测为窗口 RMS、逐声道**（检测与接入见 ../Audio/AGENTS.md §3.1；`TrackBaseNode` 双 `LevelDetector` 各测一声道，master 同）——响应灵敏又无逐 block 抖动；填充为 **LED 灯带**（非连续条）：等高分段（LED 高 4px、间隙 1px，段数随条高自适应，`mixerMeterLedHeight`/`mixerMeterLedGap`），**每段颜色为连续渐变**——按段在条内的位置以**幂次曲线**在 `--meter-low`（蓝，条底）与 `--meter-high`（红，条顶）间取色（`t = (i/(n-1))^mixerMeterGradientPower`，指数 3.0），**蓝色主导低/中电平区，仅接近条顶（约 -6 dBFS 起）才向红色过渡**，不按 dBFS 分段设色；段在填充达到其中心时点亮，未点亮段为 `meterLedOffColour`（`--bg-surface` 压暗）。**立体声轨把 12px 列左右均分成两条紧贴的 6px 半条**（无间隙——两个声道的电平贴在一起，各自显示对应声道电平）；**单声道轨显示单条**（取两声道较大值——其两声道携带同一被声像放置的 mono 信号）；master 恒立体声恒拆两条。**刻度线**：0/-3/-6/-12/-24 dBFS 位置各一条 1px `--text-tertiary` 横线（贯穿条宽；立体声拆分时两半条各画半条、相接成整线），**刻线右侧画对应 dBFS 数值**（等宽 **12px** `--text-tertiary`——与推子刻度数字同规格，读作背景辅助；**右对齐成列**于表条右侧（列右缘 = 表右缘 + 2px + 最长标签宽度，数字列整体在表外不被遮挡）、垂直居中于刻线，位于拇指行程左缘之外不被遮挡；立体声拆分时两半条共享同一数值列），位置按本条刻度映射反算（0/-3/-6/-12/-24 dBFS 对应 1.00/0.95/0.90/0.80/0.43）；相邻刻度线间距 < 16px（`meterScaleMinGap`——刻度带 12px 数值标签、标签高约 16px，防标签重叠）时自上而下按序隐藏，防止糊成实块 |
| 音量推子 | 轨道为**细白线**：2px 宽、`faderLineColour`（白 45% 透明度——压暗的白线在深色面板上不刺眼）、居中于推子列；**滑动时不对轨道着色**（无 accent 填充，拇指位置即值）；**拇指 14×20**（高/窄，真实推子比例）、`faderThumbColour`（`--text` 向面板色插值 25% 的**实色**——压暗不透明，透明会透出电平表）填充、3px 圆角；**行程为 dB 对数刻度**（滑杆内部 0..1 归一化，`gainToNormalized`/`normalizedToGain` 双向转换，二者精确互逆——互逆性是硬性约束，需数值验证（v → gain → v' 往返）；中段公式符号写反会使 30Hz 同步回写的拇指每 tick 跳回错误位置）：+6 dB = 顶端、**0 dB 线在行程 85% 处（顶端下 15%）**、底端 = -∞ 静音；分段映射 +6/0/-3/-6/-12/-24 dB → 行程 1.00/0.85/0.72/0.60/0.40/0.20（自顶向下依次占 15%/13%/12%/20%/20% 行程，-24~-70 dB 占余下 20%），零线附近（0~-6 dB）最精细。**dB 刻度**：推子线**右侧**画 +6/0/-3/-6/-12/-24 dB 数字（等宽 **12px**、`--text-tertiary`——比示数更小更暗，读作背景辅助；**右对齐成列**于条右缘 2px，位于拇指行程右缘之外，数字不被拇指遮挡）与 1px `--text-tertiary` 刻度短线（从推子线向数字方向固定长度，画在拇指之下——拇指经过时压住短线，同硬件推子惯例）；位置按本推子映射（+6/0/-3/-6/-12/-24 dB 对应 1.00/0.85/0.72/0.60/0.40/0.20）；相邻标签间距 < 16px（`faderScaleMinGap`）时自上而下按序隐藏：短行程只显示 +6/0/-12/-24，随推子区高度增加逐级显示更多，防重叠 |
| 数值示数（pan 下方、推子区域内底部） | 位置与样式见 §5.4b/§6.6；**显示规则**：pan 居中显示 `C`，否则 `L`/`R` + 四舍五入百分数（`L34`、`R84`，四舍五入为 0 时按 `C`）；推子显示 dB（显式符号，整值不带小数：`0dB`、`-5dB`、`-5.3dB`、`+6dB`），静音（增益 < 1e-6）显示 `-inf`，显示下限 -70 dB；**输入规则**（双击编辑，不区分大小写、忽略空格）：推子接受纯数字或数字+`dB`（`-5`、`5dB`、`3.5 db`，`-inf`/`+inf` 映射静音/最大，越界值夹取到 +6 ~ -70 dB），pan 接受 `L`/`R`+数字、`C` 或 `0`（`L34`、`r 84`、`0` 与 `C` 等价，越界夹取 ±100）；非法输入提交后回退引擎值 |
| Master Strip | 与普通通道条统一：面板色底 + **底部 24px `--accent` 条** + textOnAccent 白字；含 INSERT/POST-FADER 插槽区（POST 与 Send 同位、可拖拽分割条）、M/S、Pan、左侧电平表列 + 推子 |

### 8.3 轨道列表视觉

| 元素 | 规范 |
|------|------|
| 行背景 | `--bg-panel`；选中（多选时全部选中行同规格）`--accent-muted` 填充；静音黑 30%；行底 1px `--divider` |
| 色条 | 8px 可见、20px 点击区（点击弹 ColorPicker，28×28 色块 4 列网格） |
| 类型图标 | 名称前 20px（§7.5，含选中态点亮）、`--text-secondary`，名称文本框内垂直居中、与名称间距 8px（布局见 §6.4 名称行） |

### 8.4 偏好设置弹窗（PreferencesWindow）

| 元素 | 规范 |
|------|------|
| 窗口 | **自定义风格窗体 ChromeWindow**（§5.13）标题 "Preferences"、720×520、可调整大小（无右下角缩放手柄） |
| 内容结构 | **左侧 tab 列表 + 页面区**：tab 列宽 160px、行高 **36px**、等宽 **16px** 左对齐（左侧 12px 内边距）；激活项 `--accent` 底 + `--text-on-accent` 文字，非激活项透明底 + `--text-primary` 文字、悬停 `--bg-hover`——同插件浏览器 tab 的状态手法（§5.12）旋转为纵向；tab 列右缘 1px `--divider` 与页面区分隔。页面区填满剩余区域，内容底 `--bg-elevated`（表单页统一，§8.8） |
| 页面 | 四个 tab：**Audio / General / Projects / Plugins**（默认选中 Audio；**Project 菜单 "Project Settings..." 直接打开 Projects 页**——`PreferencesWindow::showProjectSettingsPage`）。各页内容见下；每页一个**常驻实例**，切换只改可见性（Audio 页的设备状态不因切页丢失），点击切换无过渡动画 |
| 设置持久化 | General（语言/主题色/明暗）与 Plugins（扫描路径）写入程序目录 `preferences.xml`（`AppSettings`，即时保存）；**Projects 页编辑的是当前工程的属性**（采样率/位深/时长），随工程持久化进 `.mxp`，不写入 preferences.xml |
| 音频页 | 原音频设置弹窗内容：状态栏 + 设备表单（见下） |
| 通用页（General） | 表单行：**Language**（ComboBox：English + `lang/` 目录中存在的语言显示名，由 `I18n::availableLanguages` 推导；**切换立即生效**——安装翻译表后 `refreshAllTexts` 走查刷新全部窗口文本，见 ../Utils/I18n.md）、**Theme Colour**（色板行：6 个 24×24 圆角预设色块、8px 间距、垂直居中；选中色块 2px `--accent` 描边、悬停 `--text-tertiary` 描边）、**Appearance**（CheckBox "Dark Mode"，§5.2b）。语言控件已生效；主题色/明暗切换持久化但**暂不生效** |
| 工程页（Projects） | **编辑当前工程的属性**（无工程打开时整页禁用；4Hz 定时器从工程回读投影，工程切换/加载时控件自动跟随，输入中的时长框跳过回读）：表单行 **Sample Rate**（ComboBox 44.1/48/88.2/96 kHz——切换即按新建/加载同一路径切换音频设备，失败弹警告并回退）、**Bit Depth**（ComboBox 16/24/32——导出默认位深）、**Duration**（TextEditor + 右侧 "min" 次要色单位（透明不拦截点击）；输入**分钟**（`5`、`5.5`）或 **M:SS**（`5:30` = 5 分 30 秒），Enter/失焦提交，非法输入回退，范围 1 秒–24 小时；显示格式：整分钟 `5`、否则 `5:30`/`0:45`）。三个值均写入 ProjectManager（采样率/位深/时长属性，见 ../App/ProjectFileFormat.md）并标记工程脏 |
| 插件页（Plugins） | 两段列表区（段标题 14px Bold 次要色）：**Scan Paths**——扫描目录列表（ListBox，行高 24px、等宽 14px、选中 `--accent-muted`；底部 "Add..."（目录选择器）/ "Remove" 按钮）：上半部分为**默认扫描位置**（`PluginScanner::getDefaultScanPaths`——系统 VST3 标准位置 + 程序目录 `plugins/`（自产插件，见 ../PluginHost/AGENTS.md §3.1），次要色、悬停提示 "Standard scan location (not removable)"、不可移除），下半部分为**用户自定义路径**（主色、可移除），路径写入 `preferences.xml`，下次扫描（重启或 RPC rescan）时与默认位置一并扫描；**Blacklisted Plugins**——扫描中崩溃被自动拉黑的插件列表（JUCE dead-man's pedal 机制），"Clear" 按钮清空黑名单并重写插件缓存（下次扫描重试） |
| 音频页状态栏 | `--bg-surface` 底、3px 圆角（标签外扩 8×4px）、等宽 **16px** Bold `--text-primary`；内容：采样率/缓冲/输出延迟/输入延迟（紧凑单行文案，完整数值见表单各行） |
| 音频页设备表单 | **自研表单行**（§8.8 统一规范，替代 JUCE `AudioDeviceSelectorComponent`）：设备类型（仅存在多个后端时）/ 输出设备 + "Test" 按钮 / 输入设备 + 实时输入电平表 / 活动输出·输入通道复选列表（立体声对，§5.2b）/ "Show advanced settings..." 开关（展开采样率、缓冲两行与设备自带 Control Panel / Reset Device 按钮）/ 活动 MIDI 输入复选列表 |
| 输入电平表 | 20Hz 轮询设备输入电平；`--bg-surface` 底 + `--state-success` 填充（`drawLevelMeter`，§9.2） |
| 错误提示 | 设备打开/配置失败经 `MessageDialog::showWarning` 弹出（与全局弹窗一致） |

设备逻辑（枚举、配置应用、通道启用的 min/max 约束、MIDI 启用）自 JUCE 组件完整移植，行为不变；行布局与文字规格遵循 §8.8。实现：`src/UI/Windows/PreferencesWindow.{h,cpp}`（弹窗 + tab 列 + 各页面）、`src/Utils/AppSettings.{h,cpp}`（preferences.xml 读写）；Audio 页复用 `src/UI/Windows/AudioSettingsPanel.{h,cpp}`。

### 8.5 其他弹窗/浮层

| 元素 | 规范 |
|------|------|
| 自动化参数选择器 | TreeView 面板底；复选框 14×14 3px 圆角（启用 `--accent`/未启用 `--bg-surface` + `--border-default` 边框）；参数名等宽 13px；分组标题等宽 12px SemiBold 次要色；**点灭已启用参数 = 删除该曲线**——先弹确认对话框（消息对话框规格，本表下两行），Yes 后删除曲线数据并移除下拉项（计入撤销；删除时参数落位曲线首点值，见 ../Audio/AGENTS.md §3.5），No/Cancel 复选框保持勾选 |
| 发送控制弹窗（SendControlPopup） | **CallOutBox 锚定发送插槽**（§5.9）：固定 220×100；内容底 `--bg-elevated`、内边距 8px；标题 "Send to \<目标名\>" 13px SemiBold 次要色；两行 24px（标签 40px 次要色 13px 等宽 + 滑杆 + 示数 44px 右对齐）：**Gain** 横向滑杆（dB 对数刻度，同推子映射）+ dB 示数、**Pan** 横向滑杆（中央刻度，同混音台 Pan）+ L/R/C 示数；示数双击弹出覆盖式编辑器（同 §5.4b 输入规则）；关闭 = 点击弹窗外任意处；30Hz 引擎投影（Timer） |
| 删除自动化曲线窗口 | **自定义风格窗体 ChromeWindow**（§5.13）不可缩放 320×520；提示文字与列表等宽 15px（行高 24px）、选中行 `--accent` 30%；内容底 `--bg-elevated` |
| 消息对话框（MessageDialog） | **自定义风格窗体 ChromeWindow**（§5.13）不可缩放；宽度 400（OK 型）/ 440（Yes-No-Cancel 型），高度随消息自动（消息区上限 12 行）；消息正文等宽 15px `--text-primary` 自动换行（保留 `\n` 硬换行）；按钮右下角右对齐：OK / Yes 为 accent 常驻选中态（同欢迎页主按钮手法），No / Cancel 为常态按钮；Esc / X = Cancel，Enter = 确认；模态（打开期间其他窗口不可交互，同原生弹窗行为） |
| 工具提示 | `--bg-elevated` 底 + `--border-default` 描边 |
| 插件编辑器窗口（PluginWindow） | **自定义风格窗体 PluginWindow**，规格见 §5.13b |
| 混音台浮动窗口（MixerWindow） | **自定义风格窗体 MixerWindow**，规格见 §5.13c |
| 进度对话框（ProgressDialog） | **自定义风格窗体 ProgressDialog**（无关闭按钮、模态；文本 + 进度条；导出窗口可取消——底部 "Cancel" 按钮，规格见 §5.13d） |
| 启动开屏页（StartupWindow） | 560×340、原生标题栏；控制台文本区等宽 15px、独立深底 `#101018`、无边框；逐行输出启动序列日志 |
| 新建工程对话框（NewProjectDialog） | **自定义风格窗体 ChromeWindow**（§5.13）不可缩放 480×330；表单行 = 标签 124px（等宽 16px 主要色）+ 控件（TextEditor 16px/ComboBox 15px，§8.8）；工程名 TextEditor（§5.8）；位置 Label（surface 底、16px 文字）+ "Browse..." 按钮（目录 FileChooser）；采样率 ComboBox（44.1/48/88.2/96 kHz，预选当前设备率）；位深 ComboBox（16/24/32，默认 24）；拷贝策略 CheckBox（§5.2b "Copy imported audio into the project"，默认勾选）；底部 "Cancel" / "Create"（accent 选中态） |
| 导出对话框（ExportDialog） | **自定义风格窗体 ChromeWindow**（§5.13）不可缩放 500×320；表单行 = 标签 124px（等宽 16px 主要色）+ 控件（TextEditor 16px，§8.8）；输出文件 TextEditor + "Browse..."（*.wav 保存）；范围 ComboBox（Whole Project / Loop Region，无循环时禁用）；位深 ComboBox（默认工程位深）；采样率 ComboBox（首项 "Project (N Hz)" + 44.1/48/88.2/96 kHz，默认跟随工程）；**导出模式行**：标签 "Export Mode" + CheckBox "Real-time export"（§5.2b，默认不勾选 = 离线渲染；勾选 = 实时导出——播放走带同时录制，见 ../Audio/AGENTS.md §3.6）；**监听行**：标签 "Monitoring" + CheckBox "Mute output during export"（§5.2b，仅实时导出有效——未勾选实时导出时禁用）；底部 "Cancel" / "Export"。默认路径 `<工程目录>/Export/<工程名>.wav`（未保存工程 = 用户主目录） |

### 8.6 轨道色派生（TrackColor）

轨道主色由用户选择（`ColorPicker` 预设 28×28 色块、4 列网格），其余颜色（波形、轨道背景、表头、推子强调、静音变体）由 `Utils/TrackColor.cpp` 从主色派生，用于：轨道列表色条、混音台名称区、编排视图片段填充、自动化包络线与控制点（§8.1）。片段填充 `waveform` 为主色**保持饱和度、提亮**（浅色背景），波形线 `waveformLine` 为主色**略降饱和、大幅压暗**（保留色相），二者色相统一、背景亮波形暗——对比来自亮度差而非饱和度差。自动化包络线/控制点用 `automationLine`（`waveform` 亮化变体基础上再提升饱和度 ×1.25，在深色 lane 与灰色幽灵片段上更醒目）并保持与全局 accent 相同的透明度/描边方案。

### 8.7 欢迎页（WelcomePage，无工程状态）

无工程状态的主界面内容（`src/UI/Windows/WelcomePage.h/cpp`，占满菜单栏以下区域）。布局：**左上角**为产品图标 + 大标题问候语同行；**按钮两行堆叠、水平居中**于标题行下方剩余空间（垂直居中）：

| 元素 | 规格 |
|------|------|
| 背景 | `--bg-base` 全区域 |
| 产品图标 | 左上角，**105×105**（= 欢迎语字号 ×2.625），`stretchToFit` 绘制 `logo.png`（1024×1024 深底方图，自带背景色，见 §7.4）；距页边 32px（`--space-8`） |
| 问候语 | **大标题字号 40px Bold（`--text-title`）`--text-primary`**，位于图标右侧 32px（`--space-8`）、**在图标行高内垂直居中**（字号小于图标高度），如 "Good afternoon, \<full user name\>"（`juce::SystemStats::getFullUserName`）；按本地时间三档英文问候：5-12 点 "Good morning" / 12-18 点 "Good afternoon" / 其余 "Good evening" |
| 新建工程按钮 | 160×36px 等宽 15px；**accent 主按钮**——`setToggleState(true)` + `setClickingTogglesState(false)` 常驻开启态（accent 底 + 白字，同插件浏览器激活 Tab 手法）；文字 "New Project" |
| 打开工程按钮 | 160×36px 等宽 15px；常态按钮（`--bg-surface` 底 + `--border-default` 边框 + `--text-primary` 字）；文字 "Open Project" |
| 按钮布局 | 两行堆叠、水平居中，行距 12px（`--space-3`）；整列在标题行下方（32px 间隔）剩余空间的垂直中部 |

欢迎页全部文字为英文（与产品定位一致——AI 与开发者友好）。进入/退出：`MainContent::updateLayoutForProjectState` 依据 `ProjectManager::isProjectOpen()` 整体切换面板可见性；无工程时窗口标题仅 "Mixotype"（无工程名/脏标记）。实现位置 `src/UI/Windows/WelcomePage.{h,cpp}`。

### 8.8 表单页统一规范（Form-Page Standard）

"一系列信息与控件"型页面——**新建工程对话框、导出对话框、偏好设置弹窗的音频页（§8.4）**——共用同一套行布局与文字规范；后续新增此类页面一律遵循：

| 条款 | 规范 |
|------|------|
| 页面骨架 | ChromeWindow（§5.13）；内容底 `--bg-elevated`；内边距 20px（`--space-5`） |
| 表单行结构 | 左标签列（**124px**）+ 8px（`--space-2`）间距 + 右控件列；行高 **28px**、控件高 **24px** 垂直居中、行距 8px |
| 行标签 | 等宽 **16px**（`--text-md`）、`--text-primary`、**左对齐**（centredLeft）、行内垂直居中、不换行超宽截断 |
| 控件内部文字 | 等宽、`--text-primary`、左对齐、禁止水平压缩（§3.3）：TextEditor 16px；ComboBox 15px（§5.3）；复选钮 16px（§5.2b） |
| 控件底 | `--bg-surface` + 1px `--border-default` + 3px 圆角（按 §5 各控件规格） |
| 信息/状态栏（如有） | `--bg-surface` 底、3px 圆角、等宽 16px Bold、`--text-primary` |
| 操作按钮 | 对话框右下角右对齐：次要动作常态按钮 + 主动作 accent 常驻选中态；**按钮文字禁止缩小字号/压缩**（`drawButtonText` 最小缩放 1.0 单行绘制，§3.3）——显示不下以省略号截断，解决方式是缩短文案 |

实现：共享辅助与常量在 `UiHelpers.h`（`styleFormLabel` / `layoutFormRow` / `formLabelWidth` / `formRowHeight`），三个页面统一引用；特殊行（按钮/电平表与控件共享控件列、复选列表）按同列常量手动布局。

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
juce::Font getComboBoxFont(...)         // 等宽 15px
void drawLinearSlider(...)              // 推子/横向滑杆（4px 轨道 + accent 填充 + 12px 滑块）
void drawRotarySlider(...)              // 旋钮
void drawLevelMeter(...)                // 偏好设置音频页输入电平表（§8.4：surface 底 + stateSuccess 填充）
void drawProgressBar(...)               // 进度条（§5.13d：surface 轨道 + accent 90% 填充，3px 圆角）
void drawTreeviewPlusMinusBox(...)      // TreeView 折叠三角（§7.2：6×6 填充三角、次要色、方向随展开态）
void drawCallOutBoxBackground(...)      // CallOutBox 弹窗表面（§2.1：elevated 底 + 1px border 描边 + 阴影）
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
// 模块间分隔条为自绘 ToolbarModuleSeparator（8px item、1px --border-default 竖线、上下各 6px 内缩）

// 字体（§3）
juce::Font getTextButtonFont(...)       // 按文字分派 14/15px
juce::Font getPopupMenuFont()           // 等宽 15px
void drawButtonText(...)                // 按钮文字：最小缩放 1.0 单行（禁止压缩/缩小字号），超宽省略号截断（§3.3/§8.8）

// 自定义窗体标题栏（§5.13/§5.13b/§5.13c）
void drawDocumentWindowTitleBar(...)    // 面板底 + 底部 1px 分割线 + 产品图标（setIcon 传入，ChromeWindow）/无图标（PluginWindow、MixerWindow 不设 setIcon）+ 主题色 "Mixotype" + 窗口名
juce::Button* createDocumentWindowButton(...) // 关闭按钮（ChromeCloseButton：方形悬停高亮 + X 图标）/ 最大化-还原按钮（ChromeMaxButton：方形描边/双矩形还原图标 + hover 底）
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
- [ ] 表单页（信息+控件型页面）遵循 §8.8（标签列 124px / 行高 28px / 左对齐标签，走 UiHelpers）
- [ ] 长文本不压缩、截断显示（§3.3）
- [ ] 中文文本渲染正常（内嵌字体覆盖）
- [ ] 高 DPI 下比例一致（相对布局而非固定像素堆叠）
- [ ] 引擎状态同步（控件是引擎状态的投影，见 ../../docs/Agents.md §2.4）

---

## 10. 设计意图溯源

> 本节记录设计意图与决策理由——了解"为什么这么做"，便于新增改动时保持设计连贯；规则本体以上文 §1–§9 为准。

### 10.1 三层背景体系

三层背景（§2.1：`--bg-base` → `--bg-panel` → `--bg-surface`）让用户自然区分 **窗口背景 → 面板背景 → 控件底层** 的层级关系——单层基底面板与背景色差过小（`#1E1E2E` vs `#2A2A3C`），层次不清晰。

### 10.2 主题色

紫色调 `#6C5CE7`（§2.2）——降低饱和度以减少视觉疲劳。换主题只改 `accentColour` 一处即整体联动（§9.4）。

### 10.3 等宽字体与数值对齐

DAW 中 BPM、播放位置、采样率等数值频繁需要列对齐，等宽字体保证对齐——这是 MiSans 选型与 §3.1"数字等宽（tabular）"要求的出发点，也是"全 UI 单一字体"决策的原因。

### 10.4 4px 栅格

基础单位 4px（§4.1）：JUCE 默认像素对齐绘制，4px 倍数避免亚像素渲染导致的模糊，与既有代码的 4/8/12px 间距习惯一致。

### 10.5 微圆角

统一 ≤3px 级微圆角、不做大圆角卡片（§4.3）：极客风格偏向直角/微圆角，大圆角会削弱专业感。

### 10.6 功能色语义化

功能状态色（§2.3）严格承载语义，不做装饰用途：红=静音/错误/播放头、黄=独奏、琥珀=分割预览、橙=插件旁路、紫=选中/激活。

### 10.7 文字渲染

全部文字抗锯齿渲染（JUCE 默认开启），保证高密度界面（§1 信息密度）下文字清晰；§3.3 字重分级用于标题/数值的层级强调。

### 10.8 HTML 原型

HTML 原型保留在 **`../../docs/prototypes/`**：`main-interface.html`（主界面 1:1 布局）、`audio-settings.html`（音频设置弹窗）。可直接在浏览器打开预览布局与 Resize 行为（拖动窗口边缘验证）；仅供追溯——实现以本文档为准。
