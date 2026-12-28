cmake_minimum_required(VERSION 3.20)

project(ShunluRecorder VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(GENERATED_WINRT_DIR "${CMAKE_BINARY_DIR}/generated" CACHE PATH
    "Directory containing the generated C++/WinRT projection (run build.ps1 first)")

if(NOT EXISTS "${GENERATED_WINRT_DIR}/winrt/Windows.Graphics.Capture.h")
    message(FATAL_ERROR
        "C++/WinRT projection not found in ${GENERATED_WINRT_DIR}.\n"
        "Run build.ps1, which regenerates the projection with the Windows SDK cppwinrt.exe.")
endif()

add_executable(ShunluRecorder WIN32
    src/main.cpp
    src/app.cpp
    src/app.h
    src/recorder.cpp
    src/recorder.h
    src/audio_capture.cpp
    src/audio_capture.h
    src/sources.cpp
    src/sources.h
    src/settings.cpp
    src/settings.h
    src/util.cpp
    src/util.h
    src/common.h
    src/app.rc
    src/app.manifest
    src/app.ico
)

target_include_directories(ShunluRecorder PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${GENERATED_WINRT_DIR}"
)

target_compile_definitions(ShunluRecorder PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

target_compile_options(ShunluRecorder PRIVATE
    /utf-8
    /W3
    /EHsc
    /MP
    /bigobj
)

target_link_libraries(ShunluRecorder PRIVATE
    d3d11
    dxgi
    mfplat
    mfreadwrite
    mfuuid
    mf
    ole32
    oleaut32
    propsys
    shlwapi
    shell32
    dwmapi
    gdiplus
    winmm
    runtimeobject
    user32
    gdi32
    comdlg32
    shcore
    advapi32
    windowsapp
)

# The manifest is embedded through app.rc; stop link.exe from generating a second one.
target_link_options(ShunluRecorder PRIVATE /MANIFEST:NO)

set_target_properties(ShunluRecorder PROPERTIES
    OUTPUT_NAME "ShunluRecorder"
)

add_custom_command(TARGET ShunluRecorder POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_SOURCE_DIR}/dist/ShunluRecorder"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:ShunluRecorder>"
        "${CMAKE_SOURCE_DIR}/dist/ShunluRecorder/ShunluRecorder.exe"
    COMMENT "Copying ShunluRecorder.exe to dist/ShunluRecorder"
)
