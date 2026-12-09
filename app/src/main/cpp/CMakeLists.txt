cmake_minimum_required(VERSION 3.22.1)
project("ps1emu")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(native-lib SHARED\n    native-lib.cpp\n    gles_renderer.cpp\n    duckstation_android_platform.cpp\n    duckstation_android_platform.h\n)

find_library(log-lib log)
find_library(android-lib android)
find_library(opensles-lib OpenSLES)
find_library(egl-lib EGL)
find_library(glesv2-lib GLESv2)
# The renderer includes GLES3/gl3.h and calls OpenGL ES 3.0 entry points.
# Android documents that native modules using GLES 3.x must link libGLESv3.
find_library(glesv3-lib GLESv3)
if(NOT glesv3-lib)
    message(FATAL_ERROR "Android GLESv3 library not found; GLES 3.0 is required")
endif()

target_link_libraries(native-lib
    ${log-lib}
    ${android-lib}
    ${opensles-lib}
    ${egl-lib}
    ${glesv3-lib}
    ${glesv2-lib}
)
