cmake_minimum_required(VERSION 3.22)
project(LoomStudio VERSION 0.3.4 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /bigobj /MP)
endif()

set(LOOM_JUCE_DIR "" CACHE PATH "Existing JUCE 8.0.10 checkout (downloaded when empty)")
set(LOOM_ASIO_DIR "" CACHE PATH "Existing Steinberg ASIO SDK checkout (downloaded when empty)")
include(FetchContent)
if(LOOM_JUCE_DIR)
    add_subdirectory("${LOOM_JUCE_DIR}" juce EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(juce)
endif()
if(WIN32 AND NOT LOOM_ASIO_DIR)
    # Steinberg's ASIO SDK, used under its GPLv3 option.
    FetchContent_Declare(asio GIT_REPOSITORY https://github.com/audiosdk/asio.git
                         GIT_TAG 496a0765b8bb9c26f764f22f9a9712a937177db2)
    FetchContent_MakeAvailable(asio)
    set(LOOM_ASIO_DIR "${asio_SOURCE_DIR}")
endif()

# JUCE is compiled once and shared by the app, the tests and the tools.
add_library(LoomJuce STATIC)
target_link_libraries(LoomJuce PRIVATE juce::juce_dsp juce::juce_audio_formats juce::juce_audio_devices juce::juce_gui_basics
    juce::juce_audio_processors juce::juce_cryptography
    PUBLIC juce::juce_recommended_config_flags)
target_compile_definitions(LoomJuce PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=0 JUCE_STRICT_REFCOUNTEDPOINTER=1 JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=0 $<$<CONFIG:Release>:NDEBUG>
    INTERFACE $<TARGET_PROPERTY:LoomJuce,COMPILE_DEFINITIONS>)
target_include_directories(LoomJuce INTERFACE $<TARGET_PROPERTY:LoomJuce,INCLUDE_DIRECTORIES>)
if(MINGW OR CMAKE_CXX_COMPILER MATCHES "zcxx")
    # JUCE 8 needs cmake/juce-mingw.patch to build with this toolchain. MSVC needs none of it.
    target_compile_definitions(LoomJuce PUBLIC LOOM_ALLOW_MINGW=1 _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A000006
                               UNICODE _UNICODE)
    target_compile_options(LoomJuce PRIVATE -w)
    target_include_directories(LoomJuce PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/cmake/shim")
    target_link_libraries(LoomJuce PUBLIC winmm shlwapi version ws2_32 dbghelp wininet ole32 oleaut32 uuid imm32 comdlg32
                          comctl32 shell32 gdi32 user32 advapi32 rpcrt4 dwrite d2d1 d3d11 dxgi dcomp dwmapi windowscodecs dxguid)
endif()

if(WIN32)
    target_compile_definitions(LoomJuce PRIVATE JUCE_ASIO=1 JUCE_WASAPI=1 JUCE_DIRECTSOUND=1)
    target_include_directories(LoomJuce PRIVATE "${LOOM_ASIO_DIR}/common" "${LOOM_ASIO_DIR}/asio/common")
endif()

# MP3 encoder (LAME 3.100, LGPL).
file(GLOB LAME_SOURCES third_party/lame/*.c)
add_library(LoomLame STATIC ${LAME_SOURCES})
target_compile_definitions(LoomLame PRIVATE HAVE_CONFIG_H NDEBUG)
target_include_directories(LoomLame PUBLIC third_party/lame)
if(NOT MSVC)
    target_compile_options(LoomLame PRIVATE -w -O3 -fno-strict-aliasing)
endif()

# Model, engine and offline renderer. No GUI dependency.
add_library(LoomCore STATIC
    src/model/Params.cpp src/model/Project.cpp src/model/Samples.cpp src/model/Document.cpp src/model/Demo.cpp src/model/NoteTools.cpp
    src/model/AudioTools.cpp src/model/Starters.cpp src/model/Coach.cpp src/model/Library.cpp src/model/MidiIO.cpp src/model/FlpImport.cpp src/model/Release.cpp
    src/engine/Instruments.cpp src/engine/MoreInstruments.cpp src/engine/Effects.cpp src/engine/Engine.cpp src/engine/Renderer.cpp
    src/host/PluginUnit.cpp src/host/PluginHost.cpp)
target_include_directories(LoomCore PUBLIC src)
target_link_libraries(LoomCore PUBLIC LoomJuce PRIVATE LoomLame)

juce_add_console_app(LoomContentTool PRODUCT_NAME "loom_content")
target_sources(LoomContentTool PRIVATE tools/ContentTool.cpp)
target_link_libraries(LoomContentTool PRIVATE LoomCore)

juce_add_console_app(LoomTests PRODUCT_NAME "loom_tests")
target_sources(LoomTests PRIVATE tests/Tests.cpp)
target_link_libraries(LoomTests PRIVATE LoomCore)
enable_testing()
add_test(NAME core COMMAND LoomTests)

file(GLOB UI_SOURCES CONFIGURE_DEPENDS src/ui/*.cpp src/app/*.cpp)
if(UI_SOURCES)
# Where the app looks for updates (tools/release.sh makes the files for it). Empty leaves the updater out.
set(LOOM_UPDATE_URL "https://raw.githubusercontent.com/Danguhh/loom-studio/main/latest.json" CACHE STRING "Address of latest.json")
juce_add_gui_app(LoomStudio PRODUCT_NAME "Loom Studio" COMPANY_NAME "Loom Studio" VERSION ${PROJECT_VERSION}
    DOCUMENT_EXTENSIONS loom ICON_BIG assets/icon.png)
juce_add_binary_data(LoomAssets SOURCES assets/fonts/Inter-400.ttf assets/fonts/Inter-500.ttf assets/fonts/Inter-600.ttf assets/icon.png CHANGELOG.md)
target_sources(LoomStudio PRIVATE ${UI_SOURCES})
target_link_libraries(LoomStudio PRIVATE LoomCore LoomAssets)
target_compile_definitions(LoomStudio PRIVATE LOOM_VERSION="${PROJECT_VERSION}" LOOM_UPDATE_URL="${LOOM_UPDATE_URL}")
if(WIN32)
    target_link_libraries(LoomStudio PRIVATE dwmapi)
endif()
if(MINGW)
    # Zig ignores -mwindows, and without this Windows opens a console window next to the app.
    target_link_options(LoomStudio PRIVATE -Wl,--subsystem,windows)
endif()
if(MINGW) # Visual Studio gets this from a pragma in JUCE
    foreach(exe LoomStudio LoomTests LoomContentTool)
        target_sources(${exe} PRIVATE packaging/manifest.rc)
    endforeach()
    set_property(SOURCE packaging/manifest.rc PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/app.manifest)
endif()
endif()

# Two small VST3 plugins for the hosting tests: cmake -DLOOM_TEST_PLUGINS=ON
option(LOOM_TEST_PLUGINS "Build the plugins used to test VST3 hosting" OFF)
if(LOOM_TEST_PLUGINS)
    foreach(kind Synth Effect)
        if(kind STREQUAL "Synth")
            set(synth TRUE)
            set(code LtSy)
        else()
            set(synth FALSE)
            set(code LtFx)
        endif()
        juce_add_plugin(LoomTest${kind} PRODUCT_NAME "Loom Test ${kind}" COMPANY_NAME "Loom Studio" PLUGIN_MANUFACTURER_CODE Loom
            PLUGIN_CODE ${code} FORMATS VST3 IS_SYNTH ${synth} NEEDS_MIDI_INPUT ${synth} VST3_AUTO_MANIFEST FALSE)
        target_sources(LoomTest${kind} PRIVATE tests/plugins/TestPlugin.cpp)
        target_compile_definitions(LoomTest${kind} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
            JUCE_USE_WINDOWS_MEDIA_FORMAT=0)
        if(MINGW OR CMAKE_CXX_COMPILER MATCHES "zcxx")
            target_compile_definitions(LoomTest${kind} PUBLIC LOOM_ALLOW_MINGW=1 _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A000006 UNICODE _UNICODE)
            target_include_directories(LoomTest${kind} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/cmake/shim")
            target_compile_options(LoomTest${kind} PUBLIC -w -Wno-date-time -Wno-error=date-time)
            target_link_libraries(LoomTest${kind} PUBLIC winmm shlwapi version ws2_32 dbghelp wininet ole32 oleaut32 uuid imm32 comdlg32
                                  comctl32 shell32 gdi32 user32 advapi32 rpcrt4 dwrite d2d1 d3d11 dxgi dcomp dwmapi windowscodecs dxguid)
        endif()
        target_link_libraries(LoomTest${kind} PRIVATE juce::juce_audio_processors juce::juce_audio_utils)
    endforeach()
endif()
