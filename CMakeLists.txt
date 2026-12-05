cmake_minimum_required(VERSION 3.22)

project(BrowserToVST VERSION 1.0.0 LANGUAGES C CXX)

# -----------------------------------------------------------------------------
# Language settings
# -----------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT MSVC)
    message(FATAL_ERROR "BrowserToVST embeds CEF and targets Windows/MSVC only.")
endif()

# -----------------------------------------------------------------------------
# JUCE 8 (fetched through CPM)
# -----------------------------------------------------------------------------
include(cmake/CPM.cmake)

CPMAddPackage(
    NAME JUCE
    GITHUB_REPOSITORY juce-framework/JUCE
    GIT_TAG 8.0.15
    GIT_SHALLOW TRUE
    OPTIONS
        "JUCE_BUILD_EXAMPLES OFF"
        "JUCE_BUILD_EXTRAS OFF"
        "JUCE_INSTALL_CMAKE_AFTER_BUILD OFF"
)

# -----------------------------------------------------------------------------
# Chromium Embedded Framework (CEF Minimal Windows 64-bit binary distribution)
# -----------------------------------------------------------------------------
# CEF must not use ATL, and the wrapper has to be built with the same /MD dynamic
# runtime as JUCE and our plugin binary (the prebuilt libcef.lib is /MD).
set(USE_ATL OFF CACHE BOOL "" FORCE)
set(USE_SANDBOX OFF CACHE BOOL "" FORCE)
set(CEF_RUNTIME_LIBRARY_FLAG "/MD" CACHE STRING "" FORCE)

set(CEF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/cef" CACHE PATH "CEF binary distribution root")

if(NOT EXISTS "${CEF_ROOT}/cmake/FindCEF.cmake")
    message(FATAL_ERROR
        "CEF was not found at '${CEF_ROOT}'.\n"
        "Run 'powershell -ExecutionPolicy Bypass -File scripts/fetch-deps.ps1' to fetch the "
        "pinned CEF Minimal Windows 64-bit build (and the uBlock Lite extension), or download "
        "one yourself from https://cef-builds.spotifycdn.com/ and extract it there so that "
        "'${CEF_ROOT}/cmake/FindCEF.cmake' exists.")
endif()

list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
find_package(CEF REQUIRED)

# Map the prebuilt import library onto a normal CMake target. The Minimal
# distribution only ships Release binaries, so both configurations point at the
# release import library.
ADD_LOGICAL_TARGET("libcef_lib" "${CEF_LIB_RELEASE}" "${CEF_LIB_RELEASE}")

# The CEF C++ wrapper: translates the C API into CefClient/CefAudioHandler etc.
add_subdirectory(${CEF_LIBCEF_DLL_WRAPPER_PATH} libcef_dll_wrapper)

if(TARGET libcef_dll_wrapper)
    # CEF compiles its own wrapper with /WX. Newer MSVC toolsets add new warnings
    # that would otherwise break an otherwise valid consumer build.
    target_compile_options(libcef_dll_wrapper PRIVATE /WX-)
endif()

# -----------------------------------------------------------------------------
# The VST3 instrument
# -----------------------------------------------------------------------------
juce_add_plugin(BrowserToVST
    COMPANY_NAME "BrowserToVST"
    BUNDLE_ID "com.browsertovst.plugin"
    PLUGIN_MANUFACTURER_CODE BTVS
    PLUGIN_CODE Btv1
    PRODUCT_NAME "BrowserToVST"
    FORMATS VST3
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES "Instrument" "Synth")

target_sources(BrowserToVST
    PRIVATE
        src/PluginProcessor.cpp
        src/PluginEditor.cpp
        src/CefRuntimeManager.cpp
        src/CefBrowserHandler.cpp
        src/CefAudioSink.h
        src/CefIncludes.h
)

target_include_directories(BrowserToVST PRIVATE src "${CEF_ROOT}")

target_compile_definitions(BrowserToVST
    PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
        _WIN32_WINNT=0x0A00
        WINVER=0x0A00
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(BrowserToVST
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_cryptography
        libcef_dll_wrapper
        libcef_lib
        ${CEF_STANDARD_LIBS}
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# -----------------------------------------------------------------------------
# CEF subprocess host (renderer / GPU / utility processes)
# -----------------------------------------------------------------------------
add_executable(BrowserToVSTCefHelper WIN32 src/SubprocessMain.cpp)

set_target_properties(BrowserToVSTCefHelper PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "BrowserToVSTCefHelper")

target_include_directories(BrowserToVSTCefHelper PRIVATE "${CEF_ROOT}")

target_compile_definitions(BrowserToVSTCefHelper
    PRIVATE
        WIN32
        _WIN32
        _WINDOWS
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0A00
        WINVER=0x0A00)

# CefExecuteProcess lives in the C++ wrapper, which forwards to the C API
# exported by libcef.dll.
target_link_libraries(BrowserToVSTCefHelper PRIVATE libcef_dll_wrapper libcef_lib ${CEF_STANDARD_LIBS})

# -----------------------------------------------------------------------------
# Delay-load libcef.dll from the VST3 module
#
# DAW plugin scanners (vst3_helper.exe, REAPER itself) load the module from an
# arbitrary folder. Without /DELAYLOAD they would fail with "libcef.dll not
# found" before the editor ever appears, because Windows resolves the ordinary
# import table against the host executable's directory. With delay loading the
# module always loads, and CefRuntimeManager preloads libcef.dll by absolute path
# from the bundle before the first CEF call.
# -----------------------------------------------------------------------------
set(BROWSER_TO_VST3_TARGET BrowserToVST_VST3)

if(TARGET ${BROWSER_TO_VST3_TARGET})
    target_link_options(${BROWSER_TO_VST3_TARGET} PRIVATE "/DELAYLOAD:libcef.dll")
    target_link_libraries(${BROWSER_TO_VST3_TARGET} PRIVATE delayimp)
endif()

# -----------------------------------------------------------------------------
# Bundle the CEF runtime next to the .vst3 binary
# -----------------------------------------------------------------------------
# Unpacked uBlock Lite (Chromium) extension; fetched by scripts/fetch-deps.ps1.
set(UBOLITE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ublock/uBOLite"
    CACHE PATH "Unpacked uBlock Lite extension directory")

add_dependencies(${BROWSER_TO_VST3_TARGET} BrowserToVSTCefHelper)

add_custom_command(
    TARGET ${BROWSER_TO_VST3_TARGET}
    POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        -DCEF_RELEASE_DIR=${CEF_ROOT}/Release
        -DCEF_RESOURCES_DIR=${CEF_ROOT}/Resources
        -DHELPER_EXE=$<TARGET_FILE:BrowserToVSTCefHelper>
        -DDEST_DIR=$<TARGET_FILE_DIR:${BROWSER_TO_VST3_TARGET}>
        -DEXTENSION_DIR=${UBOLITE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyCefRuntime.cmake
    COMMENT "Bundling CEF runtime + helper into the VST3 bundle"
    VERBATIM)
