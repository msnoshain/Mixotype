cmake_minimum_required(VERSION 3.22)
project(MixotypePlugins VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 复用主仓库 vendored 的 JUCE（含四处修补，见 docs/DevelopmentEnvironment.md §7；
# 与 DAW 本体共用同一份源码，插件工程是独立 CMake 工程，构建互不影响）。
add_subdirectory(../src/ThirdParty/JUCE ${CMAKE_CURRENT_BINARY_DIR}/ThirdParty/JUCE)

# 构建格式：默认 VST3 + Standalone（开发调试用独立宿主）。
# AU/AUv3 只能在 macOS 上构建（.component 是苹果产物），在 macOS 上构建时覆盖此选项即可：
#   cmake -S plugins -B plugins/build-mac -DMIXO_PLUGIN_FORMATS="VST3;AU;Standalone"
# AAX 需要 Avid SDK（专有授权，见 docs/Agents.md §7.2 讨论），LV2 为实验性（主要 Linux 生态）。
set(MIXO_PLUGIN_FORMATS "VST3;Standalone" CACHE STRING
    "Plugin formats to build, separated by ';' (VST3, AU, AUv3, AAX, LV2, Standalone)")

# ---- 插件目标 ----
# 新增插件：每个插件一个 juce_add_plugin 目标（4 字符厂商码 + 4 字符插件码），
# 源码目录 plugins/<name>/，之后补 target_sources。命名：增益类前缀 Mixo（MixoGain），
# 效果器类前缀 Proto（ProtoEQ / ProtoComp / ProtoL）。

juce_add_plugin(MixoGain
    PRODUCT_NAME "MixoGain"
    PLUGIN_NAME "MixoGain"
    PLUGIN_MANUFACTURER_CODE "MXOT"
    PLUGIN_CODE "GAIN"
    DESCRIPTION "Simple gain plugin (example)"
    COMPANY_NAME "Mixotype"
    VERSION "0.1.0"
    BUNDLE_ID "com.mixotype.plugins.gain"
    FORMATS ${MIXO_PLUGIN_FORMATS}
)

juce_generate_juce_header(MixoGain)

target_sources(MixoGain PRIVATE
    common/ui/MixoKnob.cpp   # 系列标准旋钮控件（common/ 共享代码，按需加入各插件目标）
    MixoGain/PluginProcessor.cpp
    MixoGain/PluginEditor.cpp
)

# 显式引入所用模块：juce_dsp（IIR/Gain/Limiter 等 DSP 组件）；
# juce_audio_utils + juce_audio_devices 为 Standalone 格式必需（JUCE 硬性要求）
target_link_libraries(MixoGain PRIVATE
    juce::juce_dsp
    juce::juce_audio_utils
    juce::juce_audio_devices
)

# 自产插件从未发布 VST2 版本，禁用 VST3/VST2 参数 ID 兼容检查（JUCE 官方指引，
# 见 juce_audio_plugin_client_VST3.cpp 头部注释；若未来发布 VST2 再重新评估）
target_compile_definitions(MixoGain PRIVATE JUCE_VST3_CAN_REPLACE_VST2=0)

# 与主工程一致：UTF-8 源码（中文注释）+ MSVC /MP 并行编译（JUCE 模块 unity 编译单元也受益）
if(MSVC)
    target_compile_options(MixoGain PRIVATE /utf-8 /MP)
endif()

# ---- ProtoEQ：10 频段参数均衡器（Pro-Q 风格，见 ProtoEQ/README.md） ----
juce_add_plugin(ProtoEQ
    PRODUCT_NAME "ProtoEQ"
    PLUGIN_NAME "ProtoEQ"
    PLUGIN_MANUFACTURER_CODE "MXOT"
    PLUGIN_CODE "PREQ"
    DESCRIPTION "Parametric EQ, up to 10 bands (bell / shelf / cut)"
    COMPANY_NAME "Mixotype"
    VERSION "0.1.0"
    BUNDLE_ID "com.mixotype.plugins.protoeq"
    FORMATS ${MIXO_PLUGIN_FORMATS}
)

juce_generate_juce_header(ProtoEQ)

target_sources(ProtoEQ PRIVATE
    common/ui/MixoKnob.cpp
    ProtoEQ/PluginProcessor.cpp
    ProtoEQ/PluginEditor.cpp
)

target_link_libraries(ProtoEQ PRIVATE
    juce::juce_dsp
    juce::juce_audio_utils
    juce::juce_audio_devices
)

target_compile_definitions(ProtoEQ PRIVATE JUCE_VST3_CAN_REPLACE_VST2=0)

if(MSVC)
    target_compile_options(ProtoEQ PRIVATE /utf-8 /MP)
endif()
