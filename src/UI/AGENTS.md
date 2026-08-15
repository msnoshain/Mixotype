# UI 模块指南（界面组件）

> 本文件是 `src/UI/` 模块的工作手册：模块职责、文件结构、红线与开发状态。**UI 视觉与布局的唯一权威是配套文档 [UiDesign.md](UiDesign.md)**（全部颜色/字体/间距/布局规格、控件样式、token 清单）——任何涉及 UI 的代码更改（视觉、布局、新控件、颜色、字体、间距）必须先读它；字符串国际化规范见 [../Utils/I18n.md](../Utils/I18n.md)。
> 全局约定（三类线程总表、全部红线、构建、已知限制）见 [../../docs/Agents.md](../../docs/Agents.md)。

## 1. 模块职责

界面组件：主界面框架（`MainContent`）、深色主题（`MixotypeLookAndFeel`，全部样式 token 唯一来源）、各功能域面板（编排视图/混音台/轨道列表/插件浏览器/走带栏/工具栏）、独立窗体家族（ChromeWindow/PluginWindow/MixerWindow/ProgressDialog 等）、共享 UI 辅助（`UiHelpers`/`RenameOverlay`/`TextRefreshable`）。

**模块边界**：本模块不直接修改引擎状态——经 `trackId` + `engine.getTrack()` 访问轨道，引擎参数经 `CommandDispatcher`/引擎公开 API 写入；控件状态是**引擎状态的投影**（30Hz 轮询或事件驱动同步），不是独立副本。音频数据/波形绘制数据来自 `ClipPeaks`/`AudioFileUtils`（见 ../Utils/AGENTS.md）。

## 2. 文件结构（每个文件的职责）

按功能域分子目录：`Common/` 公用控件、`Windows/` 独立窗体、`Arrangement/` 编排视图、`Mixer/` 混音台、`TrackList/` 轨道列表、`Browser/` 插件浏览器、`Transport/` 走带栏；`MainContent`/`MixotypeLookAndFeel`/`RenameOverlay`/`UiHelpers`/`TextRefreshable` 在根：

```
src/UI/
├── MainContent.h/cpp         # 主界面框架：菜单栏 + 各面板布局 + 文件动作（各面板的组装点）
├── MixotypeLookAndFeel.h/cpp # 深色主题（全部样式 token 唯一来源，各子目录组件经 ../MixotypeLookAndFeel.h 引用）
├── RenameOverlay.h/cpp       # 共享双击改名浮层（轨道列表与混音台复用）
├── UiHelpers.h               # 共享 UI 辅助：菜单跟随鼠标锚点、清整条自动化曲线、自动化参数 UI 显示名翻译（translateAutomationParamName）
├── TextRefreshable.h         # 语言切换刷新接口（refreshTexts 虚接口 + refreshAllTexts 全窗口走查；长驻组件实现接口重设静态文本，见 ../Utils/I18n.md）
├── Common/                   # 公用控件（跨域通用组件放此处）
│   ├── ToolBarFactory.h/cpp  # 工具栏模块工厂（juce::ToolbarItemFactory 子类：模块注册表 + createItem + 自绘模块分隔条 ToolbarModuleSeparator）
│   ├── TimeAxisModule.h/cpp  # 时间轴设置模块（juce::ToolbarItemComponent 子类：拍号/Snap Precision/Snap Mode/Follow，30Hz 轮询引擎）
│   └── ClipToolbarModule.h/cpp  # 片段工具栏模块（ToolModule 三键鼠标工具切换 Select/Pan/Split；ClipProcessModule 五按钮：归一化/反向/伸缩/移调/交叉淡化）
├── Windows/                  # 独立窗体
│   ├── ChromeWindowBase.h/cpp # 自定义风格窗体共享行为基类：非原生标题栏 DocumentWindow（标题栏拖动协调 + 关闭按钮常驻可用 + 自绘 1px 边框；纯 JUCE，规格 UiDesign.md §5.13）
│   ├── ChromeWindow.h/cpp    # 自定义风格窗体：26px 细标题栏 + 产品图标 + 品牌字 + 关闭按钮（ChromeWindowBase 子类，规格 UiDesign.md §5.13）
│   ├── PluginWindow.h/cpp    # 插件编辑器窗口（ChromeWindowBase 子类：24px 标题栏——Mixotype 品牌字 + "Insert - 插件名"（无产品图标）+ 关闭按钮；始终置顶、不进任务栏；未处理按键转发主窗体，规格 UiDesign.md §5.13b）
│   ├── MixerWindow.h/cpp     # 混音台浮动窗口（ChromeWindowBase 子类：24px 标题栏 "Mixer" + 关闭（隐藏）/最大化还原/左下箭头停靠按钮；始终置顶、不进任务栏；未处理按键转发主窗体；停靠 MixerPanel 重挂载为内容，规格 UiDesign.md §5.13c）
│   ├── StartupWindow.h/cpp   # 启动开屏页（控制台文本显示，启动序列逐行输出）
│   ├── PreferencesWindow.h/cpp  # 偏好设置弹窗（ChromeWindow 子类：左侧 tab 列表 + 页面区；Audio 页复用 AudioSettingsPanel，General/Projects/Plugins 页经 AppSettings 持久化；General 页语言下拉框由 I18n 驱动，切换立即生效）
│   ├── AudioSettingsPanel.h/cpp # 音频设备设置表单（Preferences 弹窗的 Audio 页）
│   ├── NewProjectDialog.h/cpp # 新建工程对话框（名称/位置/采样率/位深/拷贝策略；确认后创建工程目录并保存空工程）
│   ├── MessageDialog.h/cpp    # 自定义消息弹窗（ChromeWindow 子类：OK / Yes-No-Cancel，模态自销毁，规格 UiDesign.md §8.5）
│   ├── WelcomePage.h/cpp      # 欢迎页（无工程状态）：左上角 105×105 产品图标（logo.png）+ 40px 大标题英文问候语（同行、间距 32px）+ 两行居中 New/Open Project 按钮（见 UiDesign.md §8.7）
│   ├── ExportDialog.h/cpp    # 导出对话框（输出路径/范围/位深/采样率，默认 工程目录/Export/）
│   └── AutomationDeleteWindow.h/cpp # 删除自动化曲线窗口（多选，ChromeWindow，见 UiDesign.md §8.5）
├── Arrangement/              # 编排视图
│   ├── ArrangementView.h/cpp # 类定义 + 核心：生命周期、布局、几何、滚动条、缩放、paint 入口
│   ├── ArrangementBottomBar.h/cpp # 底部缩放条（全窗宽，MainContent 布局）：全局 M/S 总开关 + 轨道高度预设下拉框 + 时间轴 zoom 滑块 + 横向滚动条；视图驱动其滚动条、30Hz 投影控件状态
│   ├── ArrangementViewRendering.cpp   # 内容绘制：标尺/lane/clip/波形/包络线/循环区
│   ├── ArrangementViewEditing.cpp     # 交互：鼠标/键盘/文件拖放、clip 编辑、值编辑窗口、文件导入
│   ├── ArrangementViewAutomationEditing.cpp # 自动化曲线编辑（加点/拖点/删点）
│   └── AutomationParamPicker.h/cpp # 自动化参数选择树（基础/插入/发送 三类，CallOutBox 弹出）
├── Mixer/                    # 混音台
│   ├── MixerPanel.h/cpp      # 面板级：布局（轨道条水平滚动视口 + master 固定右侧）、timer 同步、插件编辑器窗口、发送菜单、插件拖放、标题行弹出/关闭按钮（关闭与走带栏开关同路径，UiDesign.md §6.6）
│   ├── MixerStrips.cpp       # TrackStrip/MasterStrip：构建、布局、引擎状态同步、FX 菜单
│   └── MixerStripComponents.cpp # 槽位组件：insert/send 槽、加号按钮、分割条与拖拽；链列表插件拖放区（InsertSlotList 为 DragAndDropTarget，普通条 INSERT 与 master PRE/POST 共用，见 UiDesign.md §5.9）
├── TrackList/                # 左侧轨道列表
│   ├── TrackPanel.h/cpp      # 轨道列表（悬浮表头：行与 lane 对齐、垂直滚动同步、rowsHost 容器裁剪滑出行；分级显示轨道头：名称 + 类型图标凹槽永远显示 / M-S toggle（与混音台绑定引擎 mute/solo）行高 <68px 隐藏 / 自动化下拉框 + 加号按钮行高 <100px 隐藏；行间 border 拖拽逐轨调高）
│   └── ColorPicker.h/cpp     # 轨道颜色选择
├── Browser/                  # 插件浏览器
│   └── PluginBrowser.h/cpp   # 插件浏览器（三模式 + 搜索）
└── Transport/                # 走带栏
    └── TransportBar.h/cpp    # 走带栏：播放控制（纯图形方形按钮）+ BPM 合并控件 + 位置 + 面板开关（混音台/插件浏览器显示切换，右缘固定）
```

新增 `.cpp` 必须加入 `CMakeLists.txt` 的 `target_sources()`（全局约定，见 docs/Agents.md §6）。

## 3. 本模块的红线（强制）

1. **样式 token（UiDesign.md §9.1）**：所有颜色/字体/间距/圆角/布局尺寸一律引用 `MixotypeLookAndFeel` 常量，**禁止在组件中硬编码样式或魔法数值**；主题换肤只改 `accentColour` 一处（辅助色计算派生，UiDesign.md §9.4）。
2. **控件状态是引擎状态的投影**（docs/Agents.md §2 约定 4）：引擎参数可能通过多种途径变化（控件自身操作、右键菜单、RPC 命令、自动化曲线等），展示引擎状态的控件必须从引擎状态同步（30Hz 轮询或事件驱动），**不得只回写不回读**——只响应自身操作而不回读引擎，会在其他途径改变参数时留下过期的控件状态。
3. **i18n（../Utils/I18n.md）**：所有用户可见字符串经 `juce::translate()`；改 UI 字符串必须同步 `src/Assets/lang/*.juce` 翻译表；长驻组件实现 `TextRefreshable::refreshTexts()`；欢迎页全部文字保持英文。
4. **运行目录资源**：UI 字体 MiSans 与产品图标 `logo.png` 为运行目录资源文件（缺失回退系统字体/跳过绘制并记日志），`getAppIcon(size)` 用预缩放缓存变体绘制，勿用原图直绘；勿删字体、logo、构建复制命令、`ICON_BIG`（详见 docs/Agents.md §6 与 UiDesign.md §3.1/§7.4）。
5. **JUCE 9 API 差异**：写码前先 grep 本地 JUCE 头确认签名（`src/ThirdParty/JUCE/`）；`Component::onMouseDown`/`deleteThisWindow` 等旧 API 已移除（完整清单见 docs/Agents.md §6）。
6. **完整红线清单见 [../../docs/Agents.md](../../docs/Agents.md) §6（全局权威）**。

## 4. 开发状态（已实现）

> 全部视觉/控件规格唯一权威见 [UiDesign.md](UiDesign.md)（布局 §6、控件 §5、面板细则 §8）；字符串与翻译规范见 [../Utils/I18n.md](../Utils/I18n.md)。

- **UI**：启动开屏页、双状态主界面（欢迎页/DAW 布局）、编排视图（片段编辑——移动/修剪/删除/复制、**剪贴板复制/剪切/粘贴（Ctrl+C/X/V，粘贴到播放头）、分割（播放头 Ctrl+E/循环点/全部选中，引擎一次快照交换切两段）、片段静音与反向（右键菜单切换，静音变暗、反向波形镜像）、拖拽式淡化手柄（片段上角直接拖动创建/调整淡化）、淡化曲线形状（右键 Fade Shape 子菜单：线性/对数/指数/余弦，阴影斜边同步按曲线绘制）、归一化（右键 Normalize，数值输入目标 dBFS）、交叉淡化（重叠片段右键 Create Crossfade）、磁吸对齐（两种方式可多选：网格线按精度吸附小节/节拍线、音频块吸附全部片段起始/结束位置 8px 容差，取最近者；均关闭则无吸附——拖拽/修剪/粘贴/导入/分割/标尺单击跳转共用）、框选（空 lane 拖框跨轨多选，accent 半透明选择框）、**增益包络/增益调整（右键 Gain Adjustment 开关：开启后片段内出现 accent 自动化折线（无点时播种平直 1.0 曲线）、波形振幅随曲线缩放、音量随曲线变化；关闭后曲线隐藏、波形复原、音量平直——包络点保留可重新开启；编辑交互与轨道自动化曲线同构：双击折线附近加点（关闭时双击本体 = 开启并加点）、拖点（时间钳制邻居间、拖拽示数 tip）、右键控制点键入 dB 示数、Delete/Backspace 删除悬停点、菜单 Clear Envelope 清空并关闭）**、离线时间伸缩/移调（右键 Time Stretch.../Pitch Shift... 数值输入，烘焙新音频、撤销恢复）**、自动化包络线编辑、循环区、多选、时间轴竖网格线、缩放中心以播放头为准、底部缩放条横跨全宽（全局 M/S 静音/独奏总开关 + 轨道高度预设下拉框 + 时间轴 zoom 滑块 + 横向滚动条）+ Height 滑块、**立体声片段上下分声道波形**（只看片段自身声道数，与轨道模式无关））、混音台（94px 轨道条、insert/send 分割条、电平表在推子左侧列（**立体声轨左右拆分 L/R 两条**）、dB 对数推子、数值示数、**推子侧 dB 刻度（+6/0/-3/-6/-12/-24 数字 + 电平表对应刻度线与数值，随推子区高度自适应隐藏防重叠）**、send 条目与 insert 同构、插槽拖拽重排、插槽右键菜单参数复制/粘贴（同款效果器间参数迁移——Paste 仅当目标插件 id 与剪贴板一致时可用、一次撤销动作）、通道条选中态与轨道菜单、Master 与普通条统一、标题行右上角弹出/关闭按钮——弹出为浮动窗口、关闭隐藏混音台且与走带栏开关同路径）、轨道列表（分级显示轨道头——名称前轨道类型图标（Audio/Group/FX 各配 Path 图标，混音台条名称上方同源，UiDesign.md §7.5）、**audio 轨 M/S 行第三按钮切换工作模式（mono/stereo 单圆环/双圆环，与混音台同源）**、行右键菜单、行拖拽重排、滚轮转发编排视图）、插件浏览器（三模式 + 搜索）、走带栏（纯图形播放按钮、Loop 有范围才可用、BPM 合并控件、面板开关）、**工具栏片段模块**（模块间 1px `--border-default` 竖线分隔，自绘 `ToolbarModuleSeparator`：8px 宽、竖线与相邻控件各留约 4px 边距；`ToolModule` 三键鼠标工具切换——Select（默认交互）/ Pan（漫游：标尺下方拖拽二维平移视图、片段不交互、手掌光标）/ Split Tool（点击片段在点击处分割、受 Snap 影响、一次撤销；激活时编排视图跟随鼠标显示黄色分割预览线——与分割同一 Snap 吸附，指示实际落点）；`ClipProcessModule`：Normalize/Reverse/Time Stretch/Pitch Shift/Crossfade 图标按钮——24×24 方形、悬停提示、30Hz 投影可用性（无选中禁用/重叠对/Reverse toggle 高亮）、参数类操作弹数值框批量应用一次撤销；标签宽度随翻译文字自适应、文字/按钮一律左对齐，图标源件 `svg_icon/` 经 svg2juce 入库 `UiHelpers::clipToolIconPath`，见 UiDesign.md §6.8）、全局快捷键（Space、Ctrl+S/O/N/W、Ctrl+Z/Y、Ctrl+C/X/V、Ctrl+E、Home/End）、独立窗体家族（ChromeWindow/PreferencesWindow/PluginWindow/MixerWindow/ProgressDialog；**导出进度窗口带取消按钮**——中断导出并删除临时文件）、**界面国际化**（英语 + 简体中文；偏好设置 General 页语言下拉框由 `lang/` 目录推导、切换立即生效；首次启动跟随系统语言）——全部视觉/控件规格唯一权威见 [UiDesign.md](UiDesign.md)（布局 §6、控件 §5、面板细则 §8），字符串与翻译规范见 [../Utils/I18n.md](../Utils/I18n.md)

## 5. 相关文档

| 文档 | 关系 |
|------|------|
| [../../docs/Agents.md](../../docs/Agents.md) | 全局工作手册：线程模型总表（§4）、全部红线（§6）、已知限制（§7.2）、工作约定（§2） |
| [UiDesign.md](UiDesign.md) | **UI 视觉与布局唯一权威**（同目录）：token/控件/布局/面板细则/设计意图溯源 |
| [../Utils/I18n.md](../Utils/I18n.md) | 界面国际化规范（字符串接入/翻译表/语言切换/新增语言） |
| [../ControlAPI/ControlApi.md](../ControlAPI/ControlApi.md) | RPC 契约（UI 与 AI 共享同一引擎语义） |
| [../Audio/AGENTS.md](../Audio/AGENTS.md) | 引擎机制（波形数据/自动化插值/电平计量等 UI 展示背后的引擎语义） |
| [../App/AGENTS.md](../App/AGENTS.md) | 工程生命周期（UI 文件动作的实现目标） |
| [../Assets/AGENTS.md](../Assets/AGENTS.md) | 自产资源（logo/lang/svg_icon 的维护规则） |
