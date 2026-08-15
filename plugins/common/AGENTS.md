# plugins/common —— 自产插件共享代码（预留）

本目录存放多个插件复用的代码，目前**尚未有实现**，目录为开发预留。

规划内容（有实际复用需求时再落代码，遵循"不过度设计"约定）：

- `dsp/` —— 跨插件 DSP 工具：滤波器系数（RBJ biquad 封装）、包络检测、电平表、
  共享的平滑参数类等（实时安全：prepare 期分配，processBlock 零分配）
- `ui/` —— 跨插件 UI 控件：knob、仪表、标签等（基于 JUCE 原生组件，不依赖 DAW 的
  MixotypeLookAndFeel——插件是独立产品，样式自成体系）

何时抽入 common：同一逻辑在 **2 个以上插件** 重复出现时（docs/Agents.md §2 约定 3）。
单个插件独有的 DSP 留在插件目录内。
