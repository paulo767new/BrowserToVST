# Copies the CEF runtime, its resources and the Chromium subprocess helper into
# the VST3 bundle's Contents/x86_64-win/ directory so that the module is fully
# self-contained and can be loaded from any folder.
#
# Invoked from CMakeLists.txt as:
#   cmake -DCEF_RELEASE_DIR=... -DCEF_RESOURCES_DIR=... -DHELPER_EXE=... -DDEST_DIR=... -P CopyCefRuntime.cmake

foreach(_required CEF_RELEASE_DIR CEF_RESOURCES_DIR HELPER_EXE DEST_DIR)
    if(NOT DEFINED ${_required})
        message(FATAL_ERROR "CopyCefRuntime.cmake: ${_required} was not provided.")
    endif()
endforeach()

if(NOT IS_DIRECTORY "${DEST_DIR}")
    message(FATAL_ERROR "CopyCefRuntime.cmake: destination '${DEST_DIR}' does not exist.")
endif()

# Chromium binaries and their loaders.
set(_cef_binaries
    libcef.dll
    chrome_elf.dll
    d3dcompiler_47.dll
    dxcompiler.dll
    dxil.dll
    libEGL.dll
    libGLESv2.dll
    vk_swiftshader.dll
    vk_swiftshader_icd.json
    vulkan-1.dll
    v8_context_snapshot.bin)

foreach(_file IN LISTS _cef_binaries)
    if(EXISTS "${CEF_RELEASE_DIR}/${_file}")
        file(COPY "${CEF_RELEASE_DIR}/${_file}" DESTINATION "${DEST_DIR}")
    else()
        message(WARNING "CEF runtime file missing from '${CEF_RELEASE_DIR}': ${_file}")
    endif()
endforeach()

# Resource bundles (icudtl.dat plus every .pak the build shipped).
file(GLOB _paks "${CEF_RESOURCES_DIR}/*.pak")
foreach(_file IN LISTS _paks)
    file(COPY "${_file}" DESTINATION "${DEST_DIR}")
endforeach()

if(EXISTS "${CEF_RESOURCES_DIR}/icudtl.dat")
    file(COPY "${CEF_RESOURCES_DIR}/icudtl.dat" DESTINATION "${DEST_DIR}")
else()
    message(WARNING "CEF resource missing: icudtl.dat")
endif()

if(IS_DIRECTORY "${CEF_RESOURCES_DIR}/locales")
    file(COPY "${CEF_RESOURCES_DIR}/locales" DESTINATION "${DEST_DIR}")
else()
    message(WARNING "CEF locales folder missing from '${CEF_RESOURCES_DIR}'.")
endif()

if(EXISTS "${HELPER_EXE}")
    file(COPY "${HELPER_EXE}" DESTINATION "${DEST_DIR}")
else()
    message(FATAL_ERROR "BrowserToVSTCefHelper.exe was not built at '${HELPER_EXE}'.")
endif()

# uBlock Lite (MV3, unpacked) lives in <bundle>/extensions/uBOLite and is passed
# to Chromium with --load-extension by CefRuntimeManager.
if(DEFINED EXTENSION_DIR AND IS_DIRECTORY "${EXTENSION_DIR}")
    file(REMOVE_RECURSE "${DEST_DIR}/extensions/uBOLite")
    file(COPY "${EXTENSION_DIR}" DESTINATION "${DEST_DIR}/extensions")
else()
    message(WARNING
        "uBlock Lite not found at '${EXTENSION_DIR}'; the browser will run without ad blocking.\n"
        "Run 'powershell -ExecutionPolicy Bypass -File scripts/fetch-deps.ps1' to fetch it.")
endif()

message(STATUS "CEF runtime bundled into ${DEST_DIR}")
