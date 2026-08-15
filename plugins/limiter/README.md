# MixoLimiter —— 限制器（目录预留）

本目录为限制器插件开发预留，**尚未有实现**。

规划要点（落地时细化）：

- 类型：峰值限制器（ceiling / release），可作 DAW 输出链保护
  （呼应 docs/Agents.md §7.2「输出端无峰值保护」已知限制）
- DSP：`juce::dsp::Limiter`（hard limiter），实时安全
- 参数：经 `AudioProcessorValueTreeState` 管理
- 注册：在 `../CMakeLists.txt` 增加 `juce_add_plugin(MixoLimiter ...)` 目标
- 命名：`MixoLimiter`，BUNDLE_ID `com.mixotype.plugins.limiter`
