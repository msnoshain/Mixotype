# MixoEQ —— 参数均衡器（目录预留）

本目录为参数 EQ 插件开发预留，**尚未有实现**。

规划要点（落地时细化）：

- 类型：参数均衡器（peaking / low-shelf / high-shelf / high-pass / low-pass 频段）
- DSP：基于 `juce::dsp::IIR::Filter` + RBJ 系数（`IIR::Coefficients`），实时安全
- 参数：各频段增益/频率/Q 值经 `AudioProcessorValueTreeState` 管理
- 注册：在 `../CMakeLists.txt` 增加 `juce_add_plugin(MixoEQ ...)` 目标
- 命名：`MixoEQ`，BUNDLE_ID `com.mixotype.plugins.eq`（与现有厂商码 MXOT 一致）
