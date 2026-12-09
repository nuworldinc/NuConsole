cmake_minimum_required(VERSION 3.22)
project(NuConsole VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE location: same pattern as the NuMic tree — ../JUCE beside the project
# if present, else the shared JUCE 8.0.4 checkout. Override: -DJUCE_DIR=...
set(_NUCONSOLE_DEFAULT_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE")
if(NOT EXISTS "${_NUCONSOLE_DEFAULT_JUCE}/CMakeLists.txt")
    set(_NUCONSOLE_DEFAULT_JUCE "/home/hatch/workspace/pro-tools-plugin-src/JUCE")
endif()
set(JUCE_DIR "${_NUCONSOLE_DEFAULT_JUCE}" CACHE PATH "Path to JUCE")
add_subdirectory(${JUCE_DIR} JUCE)

set(NUCONSOLE_SOURCES
    Source/Engine/ChannelStrip.cpp
    Source/Engine/ConsoleEngine.cpp
    Source/Engine/ConsoleState.cpp
    Source/Hosting/PluginHost.cpp
    Source/Print/PrintEngine.cpp)

set(NUCONSOLE_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_DISPLAY_SPLASH_SCREEN=0)

set(NUCONSOLE_LIBS
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# The console app (Stage A shell; the approved board face is Stage B).
juce_add_gui_app(NuConsole PRODUCT_NAME "NuConsole")
juce_generate_juce_header(NuConsole)
target_sources(NuConsole PRIVATE
    Source/App/Main.cpp
    Source/App/MainComponent.cpp
    Source/App/BoardStyle.cpp
    Source/App/StripComponents.cpp
    Source/App/LibraryComponents.cpp
    ${NUCONSOLE_SOURCES})
target_include_directories(NuConsole PRIVATE Source)
target_compile_definitions(NuConsole PRIVATE ${NUCONSOLE_DEFS})
target_link_libraries(NuConsole PRIVATE ${NUCONSOLE_LIBS})

# ---------------------------------------------------------------------------
# Out-of-process plug-in scanner helper. A plug-in that crashes the scan
# kills this helper, not the console; the file gets blacklisted.
juce_add_console_app(NuConsoleScanner PRODUCT_NAME "NuConsoleScanner")
juce_generate_juce_header(NuConsoleScanner)
target_sources(NuConsoleScanner PRIVATE Scanner/ScannerMain.cpp)
target_compile_definitions(NuConsoleScanner PRIVATE ${NUCONSOLE_DEFS})
target_link_libraries(NuConsoleScanner PRIVATE
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_gui_extra
    juce::juce_recommended_config_flags)

# ---------------------------------------------------------------------------
# Face-shot renderer (Stage B): renders the running build offscreen for
# Nia's check against the approved design set (NuMic/NuVox face-shot pattern).
juce_add_console_app(NuConsoleFaceShot PRODUCT_NAME "NuConsoleFaceShot")
juce_generate_juce_header(NuConsoleFaceShot)
target_sources(NuConsoleFaceShot PRIVATE
    Source/App/FaceShotMain.cpp
    Source/App/MainComponent.cpp
    Source/App/BoardStyle.cpp
    Source/App/StripComponents.cpp
    Source/App/LibraryComponents.cpp
    ${NUCONSOLE_SOURCES})
target_include_directories(NuConsoleFaceShot PRIVATE Source)
target_compile_definitions(NuConsoleFaceShot PRIVATE ${NUCONSOLE_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(NuConsoleFaceShot PRIVATE ${NUCONSOLE_LIBS})

# ---------------------------------------------------------------------------
# Headless test harness (same pattern as NuMicTest).
juce_add_console_app(NuConsoleTest PRODUCT_NAME "NuConsoleTest")
juce_generate_juce_header(NuConsoleTest)
target_sources(NuConsoleTest PRIVATE Tests/TestMain.cpp ${NUCONSOLE_SOURCES})
target_include_directories(NuConsoleTest PRIVATE Source)
target_compile_definitions(NuConsoleTest PRIVATE ${NUCONSOLE_DEFS})
target_link_libraries(NuConsoleTest PRIVATE ${NUCONSOLE_LIBS})
