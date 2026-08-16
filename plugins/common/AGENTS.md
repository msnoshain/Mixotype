# plugins/common —— 自产插件共享代码

本目录存放多个插件复用的代码。已实现：

```
plugins/common/
├── AGENTS.md            # 本指南
└── ui/
    ├── MixoKnob.h/cpp   # Mixotype 系列标准旋钮控件（微蓝灰半透明圆形 + 品牌紫提亮指针 +
                         # 圆形拖拽 + 拖拽悬浮数值气泡，半径实例化时可配（0 = 自适应），
                         # 基于 juce::Slider）
```

- `ui/` —— 跨插件 UI 控件（基于 JUCE 原生组件，不依赖 DAW 的 MixotypeLookAndFeel——
  插件是独立产品，样式自成体系，见 plugins/AGENTS.md §4）
- `dsp/` —— 跨插件 DSP 工具（预留）：滤波器系数（RBJ biquad 封装）、包络检测、
  电平表、共享的平滑参数类等（实时安全：prepare 期分配，processBlock 零分配）

抽入规则：同一逻辑在 **2 个以上插件** 重复出现时抽入（docs/Agents.md §2 约定 3）。
例外：`ui/MixoKnob` 定位为**系列标准控件**（用户指定"整个 Mixotype 系列产品的标准旋钮
样式"），首个插件 MixoGain 即引入，后续插件（ProtoEQ 等）直接复用，不重复造轮子。
单个插件独有的逻辑留在插件目录内。

新控件加入 `plugins/CMakeLists.txt` 对应插件目标的 `target_sources()`（docs/Agents.md §6）。
