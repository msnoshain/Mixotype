# MixoCompressor —— 压缩器（目录预留）

本目录为压缩器插件开发预留，**尚未有实现**。

规划要点（落地时细化）：

- 类型：动态范围压缩器（threshold / ratio / attack / release / makeup gain）
- DSP：`juce::dsp::Compressor` 或 `CompressorProcessor`（含 Ballistics 平滑），实时安全
- 参数：经 `AudioProcessorValueTreeState` 管理
- 注册：在 `../CMakeLists.txt` 增加 `juce_add_plugin(MixoCompressor ...)` 目标
- 命名：`MixoCompressor`，BUNDLE_ID `com.mixotype.plugins.compressor`
