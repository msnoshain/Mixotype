cmake_minimum_required(VERSION 3.22)
project(Mixotype VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(src/ThirdParty/JUCE)

juce_add_gui_app(Mixotype
    PRODUCT_NAME "Mixotype"
    COMPANY_NAME "Mixotype"
    BUNDLE_ID "com.mixotype.app"
    VERSION "0.1.0"
    # App icon (first-party asset, src/Assets/logo.png, 1024×1024): JUCE generates the
    # platform icon from this one source at configure time (Windows: icon.ico embedded in
    # the exe; macOS: .icns in the bundle; iOS: xcassets). Used for the exe/explorer icon,
    # the taskbar button and the native title-bar icon. Not copied to the run directory —
    # the UI-drawn copies load the PNG file instead (see the POST_BUILD step below).
    ICON_BIG ${CMAKE_CURRENT_SOURCE_DIR}/src/Assets/logo.png
)

juce_generate_juce_header(Mixotype)

# UI font (MiSans, Beijing Xiaomi Mobile Software Co., free for commercial use, see
# src/ThirdParty/Fonts/MiSans-LICENSE.txt): a modern gothic (sans-serif) face designed for
# screen UI.
# The fonts ship as **resource files in the run directory** (not embedded in the exe):
# copied next to the exe after the build, read at runtime by
# MixotypeLookAndFeel::getUiTypeface from the exe directory; the system font is used as a
# fallback when the files are missing. The product icon (logo.png) ships the same way:
# copied next to the exe and loaded lazily by MixotypeLookAndFeel::getAppIcon for the
# ChromeWindow title bars and the welcome page (the exe's own app icon comes from
# ICON_BIG above, not from this copy).
add_custom_command(TARGET Mixotype POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ThirdParty/Fonts/MiSans-Regular.ttf
        ${CMAKE_CURRENT_SOURCE_DIR}/src/ThirdParty/Fonts/MiSans-Bold.ttf
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Assets/logo.png
        $<TARGET_FILE_DIR:Mixotype>)

# UI translation tables (i18n): shipped as resource files next to the exe
# like the fonts/logo, read at runtime by I18n from <exe>/lang/; English is
# the built-in source language and needs no file (see src/Utils/I18n.md).
add_custom_command(TARGET Mixotype POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Assets/lang
        $<TARGET_FILE_DIR:Mixotype>/lang)

target_sources(Mixotype PRIVATE
    src/App/Main.cpp
    src/App/StartupSequence.cpp
    src/App/ProjectManager.cpp
    src/Audio/Track.cpp
    src/Audio/Engine.cpp
    src/Audio/EngineTrackManagement.cpp
    src/Audio/EngineGraph.cpp
    src/Audio/AutomationSystem.cpp
    src/PluginHost/PluginScanner.cpp
    src/PluginHost/PluginFactory.cpp
    src/PluginHost/ScanProtector.cpp
    src/ControlAPI/JsonRpcServer.cpp
    src/ControlAPI/CommandDispatcher.cpp
    src/ControlAPI/ExecutionContext.cpp
    src/ControlAPI/Params.cpp
    src/ControlAPI/AudioMonitor.cpp
    src/ControlAPI/methods/ProjectMethods.cpp
    src/ControlAPI/methods/HistoryMethods.cpp
    src/ControlAPI/methods/TransportMethods.cpp
    src/ControlAPI/methods/TrackMethods.cpp
    src/ControlAPI/methods/ClipMethods.cpp
    src/ControlAPI/methods/PluginMethods.cpp
    src/ControlAPI/methods/AutomationMethods.cpp
    src/ControlAPI/methods/AudioMethods.cpp
    src/ControlAPI/methods/SystemMethods.cpp
    src/Utils/TrackColor.cpp
    src/Utils/AudioFileUtils.cpp
    src/Utils/ClipPeaks.cpp
    src/Utils/TimeStretch.cpp
    src/Utils/PitchShift.cpp
    src/Utils/AppLogger.cpp
    src/Utils/AppSettings.cpp
    src/Utils/I18n.cpp
    src/Utils/CrashHandler.cpp
    src/UI/MainContent.cpp
    src/UI/MixotypeLookAndFeel.cpp
    src/UI/RenameOverlay.cpp
    src/UI/Common/ToolBarFactory.cpp
    src/UI/Common/TimeAxisModule.cpp
    src/UI/Common/ClipToolbarModule.cpp
    src/UI/Windows/StartupWindow.cpp
    src/UI/Windows/ChromeWindowBase.cpp
    src/UI/Windows/ChromeWindow.cpp
    src/UI/Windows/MessageDialog.cpp
    src/UI/Windows/ProgressDialog.cpp
    src/UI/Windows/PluginWindow.cpp
    src/UI/Windows/MixerWindow.cpp
    src/UI/Windows/AudioSettingsPanel.cpp
    src/UI/Windows/PreferencesWindow.cpp
    src/UI/Windows/NewProjectDialog.cpp
    src/UI/Windows/WelcomePage.cpp
    src/UI/Windows/ExportDialog.cpp
    src/UI/Windows/AutomationDeleteWindow.cpp
    src/UI/Arrangement/ArrangementView.cpp
    src/UI/Arrangement/ArrangementBottomBar.cpp
    src/UI/Arrangement/ArrangementViewRendering.cpp
    src/UI/Arrangement/ArrangementViewEditing.cpp
    src/UI/Arrangement/ArrangementViewAutomationEditing.cpp
    src/UI/Arrangement/AutomationParamPicker.cpp
    src/UI/Mixer/MixerPanel.cpp
    src/UI/Mixer/MixerStrips.cpp
    src/UI/Mixer/MixerStripComponents.cpp
    src/UI/TrackList/TrackPanel.cpp
    src/UI/TrackList/ColorPicker.cpp
    src/UI/Browser/PluginBrowser.cpp
    src/UI/Transport/TransportBar.cpp
)

target_compile_definitions(Mixotype PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_HOST=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_VST2=0
)

# Compile sources as UTF-8: MSVC interprets BOM-less UTF-8 source files with the system
# code page (GBK) by default, and byte sequences of CJK comments could swallow newlines
# and cause parse errors (C2447). /utf-8 sets both the source and execution character sets.
if(MSVC)
    target_compile_options(Mixotype PRIVATE /utf-8)
    # Parallel compilation: all translation units (the app sources plus the JUCE module
    # unity TUs) live in a single MSBuild project, and MSBuild invokes cl.exe serially
    # within a project by default (cmake --build --parallel does not help). /MP spawns one
    # cl.exe per logical core, cutting a ~28-TU header-touch rebuild from ~4.5 min to
    # roughly a minute on this machine. Note: /MP is incompatible with /Yc (PCH creation);
    # do not add precompiled headers to this target without dropping /MP.
    target_compile_options(Mixotype PRIVATE /MP)
endif()

target_link_libraries(Mixotype PRIVATE
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_gui_extra
)
