cmake_minimum_required(VERSION 3.22.1)
project("xperiaplayemu")

add_library(native-lib SHARED native-lib.cpp gles_renderer.cpp)

find_library(log-lib log)
find_library(android-lib android)
find_library(opensles-lib OpenSLES)
find_library(egl-lib EGL)
find_library(glesv2-lib GLESv2)
target_link_libraries(native-lib ${log-lib} ${android-lib} ${opensles-lib} ${egl-lib} ${glesv2-lib})
