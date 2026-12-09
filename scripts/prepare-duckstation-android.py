#!/usr/bin/env python3
"""Apply narrowly-scoped Android-only build-system adjustments to the pinned GPLv3 source."""
# SoundTouch source retrieval is pinned and SHA-256 verified by the Android build workflow.
from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve()
deps = root / "CMakeModules/DuckStationDependencies.cmake"
dep_root = root / "dep/CMakeLists.txt"

def replace_once(path: Path, old: str, new: str) -> None:
    data = path.read_text()
    count = data.count(old)
    if count != 1:
        raise SystemExit(f"Expected exactly one match in {path}: {old[:90]!r}; found {count}")
    path.write_text(data.replace(old, new))


def replace_all(path: Path, old: str, new: str) -> None:
    data = path.read_text()
    count = data.count(old)
    if count < 1:
        raise SystemExit(f"Expected at least one match in {path}: {old[:90]!r}")
    path.write_text(data.replace(old, new))

# The pinned upstream helper predates Android as a first-class platform.
# NDK sets CMAKE_SYSTEM_NAME=Android and ANDROID=TRUE; accept it explicitly.
replace_once(
    root / "CMakeModules/DuckStationUtils.cmake",
    '\telseif(BSD)\n\t\tmessage(STATUS "Building for *BSD.")\n\telse()',
    '\telseif(BSD)\n\t\tmessage(STATUS "Building for *BSD.")\n\telseif(ANDROID)\n\t\tmessage(STATUS "Building for Android.")\n\telse()',
)

# Some optional dependencies (Cubeb/Speex) are intentionally omitted on Android.
# Keep the shared warning helper safe for any target not built on this platform.
replace_once(
    root / "CMakeModules/DuckStationUtils.cmake",
    '\tif(MSVC)\n\t\ttarget_compile_options(${target} PRIVATE "/W0")\n\telse()\n\t\ttarget_compile_options(${target} PRIVATE "-w")\n\tendif()',
    '\tif(TARGET ${target})\n\t\tif(MSVC)\n\t\t\ttarget_compile_options(${target} PRIVATE "/W0")\n\t\telse()\n\t\t\ttarget_compile_options(${target} PRIVATE "-w")\n\t\tendif()\n\tendif()',
)

# Android vcpkg lunasvg 3.x no longer ships the legacy lunasvg_c.h API used by
# this pinned Dear ImGui SVG-font adapter. SVG-in-OpenType rendering is not
# required by the Android core build; regular FreeType font rendering remains enabled.
# Android has no libbacktrace package in the pinned NDK/vcpkg setup. Use the
# source's existing minimal fallback crash-handler implementation on Android;
# this avoids pulling desktop libbacktrace APIs into the mobile build.
replace_once(
    root / "src/common/crash_handler.cpp",
    "#elif !defined(__APPLE__)\n",
    "#elif !defined(__APPLE__) && !defined(__ANDROID__)\n",
)


# This archived DuckStation revision has eight LOGLEVEL values, but its Android
# log-priority table contains ten entries from a later revision. Keep the table
# aligned with LOGLEVEL_COUNT so Clang accepts the Android build.
replace_once(
    root / "src/common/log.cpp",
    """  static constexpr int logPriority[LOGLEVEL_COUNT] = {
    ANDROID_LOG_INFO,  // NONE
    ANDROID_LOG_ERROR, // ERROR
    ANDROID_LOG_WARN,  // WARNING
    ANDROID_LOG_INFO,  // PERF
    ANDROID_LOG_INFO,  // INFO
    ANDROID_LOG_INFO,  // VERBOSE
    ANDROID_LOG_DEBUG, // DEV
    ANDROID_LOG_DEBUG, // PROFILE
    ANDROID_LOG_DEBUG, // DEBUG
    ANDROID_LOG_DEBUG, // TRACE
  };""",
    """  static constexpr int logPriority[LOGLEVEL_COUNT] = {
    ANDROID_LOG_INFO,  // NONE
    ANDROID_LOG_ERROR, // ERROR
    ANDROID_LOG_WARN,  // WARNING
    ANDROID_LOG_INFO,  // INFO
    ANDROID_LOG_INFO,  // VERBOSE
    ANDROID_LOG_DEBUG, // DEV
    ANDROID_LOG_DEBUG, // DEBUG
    ANDROID_LOG_DEBUG, // TRACE
  };""",
)

replace_once(
    root / "dep/imgui/include/imconfig.h",
    "#define IMGUI_ENABLE_FREETYPE_LUNASVG\n",
    "// #define IMGUI_ENABLE_FREETYPE_LUNASVG (disabled for Android: legacy lunasvg_c.h API)\n",
)

replace_once(
    deps,
    "find_package(lunasvg 2.4.1 REQUIRED)",
    "find_package(lunasvg CONFIG REQUIRED)",
)

# DuckStation's desktop build expects SoundTouchDLL, but Android uses the
# static SoundTouch library (vcpkg intentionally disables the DLL feature).
# Provide the expected target name as an alias to the real static target.
replace_once(
    deps,
    "find_package(SoundTouch 2.3.3 REQUIRED)",
    "find_package(SoundTouch 2.3.3 REQUIRED)\nif(TARGET SoundTouch::SoundTouch AND NOT TARGET SoundTouch::SoundTouchDLL)\n  add_library(SoundTouch::SoundTouchDLL ALIAS SoundTouch::SoundTouch)\nendif()",
)

replace_once(
    deps,
    "find_package(SDL2 2.30.6 REQUIRED)\n",
    "if(NOT ANDROID)\n  find_package(SDL2 2.30.6 REQUIRED)\nendif()\n",
)
replace_once(
    deps,
    "find_package(DiscordRPC 3.4.0 REQUIRED)\n",
    "if(NOT ANDROID)\n  find_package(DiscordRPC 3.4.0 REQUIRED)\nendif()\n",
)
replace_once(
    deps,
    "if(NOT WIN32)\n  find_package(CURL REQUIRED)\nendif()",
    "if(NOT WIN32 AND NOT ANDROID)\n  find_package(CURL REQUIRED)\nendif()",
)
replace_once(
    deps,
    "if(NOT WIN32 AND NOT APPLE)\n  find_package(Libbacktrace REQUIRED)\nendif()",
    "if(NOT WIN32 AND NOT APPLE AND NOT ANDROID)\n  find_package(Libbacktrace REQUIRED)\nendif()",
)
replace_once(
    dep_root,
    "add_subdirectory(cubeb EXCLUDE_FROM_ALL)\n",
    "if(NOT ANDROID)\n  add_subdirectory(cubeb EXCLUDE_FROM_ALL)\nendif()\n",
)

# The Android vcpkg SoundTouch port is static and does not install the legacy
# C DLL wrapper header. Use the upstream C++ SoundTouch API on Android instead.
replace_once(
    root / "src/util/audio_stream.cpp",
    '#include "soundtouch/SoundTouchDLL.h"\n',
    '',
)
for old, new in [
    ("soundtouch_clear(m_soundtouch);", "m_soundtouch->clear();"),
    ("soundtouch_setTempo(m_soundtouch, m_nominal_rate);", "m_soundtouch->setTempo(m_nominal_rate);"),
    ("soundtouch_setRate(m_soundtouch, tempo);", "m_soundtouch->setRate(tempo);"),
    ("soundtouch_setRate(m_soundtouch, m_nominal_rate);", "m_soundtouch->setRate(m_nominal_rate);"),
    ("soundtouch_setTempo(m_soundtouch, tempo);", "m_soundtouch->setTempo(tempo);"),
    ("m_soundtouch = soundtouch_createInstance();", "m_soundtouch = new soundtouch::SoundTouch();"),
    ("soundtouch_setSampleRate(m_soundtouch, m_sample_rate);", "m_soundtouch->setSampleRate(m_sample_rate);"),
    ("soundtouch_setChannels(m_soundtouch, m_output_channels);", "m_soundtouch->setChannels(m_output_channels);"),
    ("soundtouch_setSetting(m_soundtouch, SETTING_USE_QUICKSEEK, m_parameters.stretch_use_quickseek);", "m_soundtouch->setSetting(SETTING_USE_QUICKSEEK, m_parameters.stretch_use_quickseek);"),
    ("soundtouch_setSetting(m_soundtouch, SETTING_USE_AA_FILTER, m_parameters.stretch_use_aa_filter);", "m_soundtouch->setSetting(SETTING_USE_AA_FILTER, m_parameters.stretch_use_aa_filter);"),
    ("soundtouch_setSetting(m_soundtouch, SETTING_SEQUENCE_MS, m_parameters.stretch_sequence_length_ms);", "m_soundtouch->setSetting(SETTING_SEQUENCE_MS, m_parameters.stretch_sequence_length_ms);"),
    ("soundtouch_setSetting(m_soundtouch, SETTING_SEEKWINDOW_MS, m_parameters.stretch_seekwindow_ms);", "m_soundtouch->setSetting(SETTING_SEEKWINDOW_MS, m_parameters.stretch_seekwindow_ms);"),
    ("soundtouch_setSetting(m_soundtouch, SETTING_OVERLAP_MS, m_parameters.stretch_overlap_ms);", "m_soundtouch->setSetting(SETTING_OVERLAP_MS, m_parameters.stretch_overlap_ms);"),
    ("soundtouch_destroyInstance(m_soundtouch);", "delete m_soundtouch;"),
    ("soundtouch_putSamples(m_soundtouch, block, CHUNK_SIZE);", "m_soundtouch->putSamples(block, CHUNK_SIZE);"),
    ("soundtouch_receiveSamples(m_soundtouch, m_float_buffer.get(), CHUNK_SIZE)", "m_soundtouch->receiveSamples(m_float_buffer.get(), CHUNK_SIZE)"),
]:
    replace_all(root / "src/util/audio_stream.cpp", old, new)

# gpu_device.cpp includes Shaderc and SPIRV-Cross C headers even when Vulkan is disabled.
# They are dynamically loaded only by Vulkan paths, so Android GLES builds need headers
# but do not link these libraries. vcpkg supplies the headers for the ARM64 triplet.
replace_once(
    root / "src/util/CMakeLists.txt",
    'target_include_directories(util PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")',
    'target_include_directories(util PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")\nif(ANDROID AND VCPKG_INSTALLED_DIR AND VCPKG_TARGET_TRIPLET)\n  target_include_directories(util PRIVATE "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")\nendif()',
)

# vcpkg's pinned shaderc 2026.2 API differs from the older Shaderc API expected
# by this archived DuckStation revision. The status-to-string helper is not
# declared by shaderc 2026.2 and is not used by this source outside its loader
# list, so do not declare/load it. Debug-info generation now takes only the
# options handle; preserve the old enable condition and use the new signature.
replace_once(
    root / "src/util/gpu_device.cpp",
    "  X(shaderc_compilation_status_to_string)                                                                              \\\n",
    "",
)
replace_once(
    root / "src/util/gpu_device.cpp",
    """  dyn_libs::shaderc_compile_options_set_generate_debug_info(options, m_debug_device,
                                                            m_debug_device && nonsemantic_debug_info);""",
    """  (void)nonsemantic_debug_info; // Shaderc 2026.2 no longer exposes the non-semantic debug flag.
  if (m_debug_device)
    dyn_libs::shaderc_compile_options_set_generate_debug_info(options);""",
)

# Shaderc 2026.2 removed shaderc_compilation_status_to_string. Preserve useful
# diagnostics by logging the numeric enum value instead of calling the removed API.
replace_all(
    root / "src/util/gpu_device.cpp",
    "dyn_libs::shaderc_compilation_status_to_string(status)",
    "std::to_string(static_cast<int>(status))",
)

# Android disables both Media Foundation and FFmpeg capture backends, so the
# initializer lists below are empty and C++ class-template argument deduction
# cannot infer std::array's element type. Spell out the element type and the
# enum-derived extent; std::array<T, 0> is valid and preserves MaxCount semantics.
replace_once(
    root / "src/util/media_capture.cpp",
    "static constexpr const std::array s_backend_names = {",
    "static constexpr std::array<const char*, static_cast<size_t>(MediaCaptureBackend::MaxCount)> s_backend_names = {",
)
replace_once(
    root / "src/util/media_capture.cpp",
    "static constexpr const std::array s_backend_display_names = {",
    "static constexpr std::array<const char*, static_cast<size_t>(MediaCaptureBackend::MaxCount)> s_backend_display_names = {",
)

replace_once(
    root / "src/util/audio_stream.h",
    "  void* m_soundtouch = nullptr;",
    "  soundtouch::SoundTouch* m_soundtouch = nullptr;",
)

# This archived revision no longer declares AudioExpansionMode or the
# audio_expansion_mode Settings member. Remove the stale Android-only assignment;
# expansion is already absent in this revision. Keep the separate Stretch fix.
replace_once(
    root / "src/core/settings.cpp",
    "  // No expansion due to license incompatibility.\n  audio_expansion_mode = AudioExpansionMode::Disabled;\n\n",
    "",
)

# This archive exposes media-capture APIs only on non-Android builds in system.h/settings.h,
# but system.cpp still compiles their call sites and implementations. Keep the feature
# disabled on Android consistently with those public declarations.
replace_once(
    root / "src/core/system.cpp",
    """  if (parameters.start_media_capture)
    StartMediaCapture({});""",
    """#ifndef __ANDROID__
  if (parameters.start_media_capture)
    StartMediaCapture({});
#endif""",
)
replace_once(
    root / "src/core/system.cpp",
    """  if (s_media_capture)
    StopMediaCapture();

  s_undo_load_state.reset();""",
    """#ifndef __ANDROID__
  if (s_media_capture)
    StopMediaCapture();
#endif

  s_undo_load_state.reset();""",
)
replace_once(
    root / "src/core/system.cpp",
    """  // Kick off media capture early, might take a while.
  if (s_media_capture && s_media_capture->IsCapturingVideo()) [[unlikely]]
  {
    if (s_media_capture->GetVideoFPS() != GetThrottleFrequency()) [[unlikely]]
    {
      const std::string next_capture_path = s_media_capture->GetNextCapturePath();
      INFO_LOG("Video frame rate changed, switching to new capture file {}", Path::GetFileName(next_capture_path));

      const bool was_capturing_audio = s_media_capture->IsCapturingAudio();
      StopMediaCapture();
      if (StartMediaCapture(std::move(next_capture_path), true, was_capturing_audio) &&
          !g_gpu->SendDisplayToMediaCapture(s_media_capture.get())) [[unlikely]]
      {
        StopMediaCapture();
      }
    }
    else
    {
      if (!g_gpu->SendDisplayToMediaCapture(s_media_capture.get())) [[unlikely]]
        StopMediaCapture();
    }
  }""",
    """#ifndef __ANDROID__
  // Kick off media capture early, might take a while.
  if (s_media_capture && s_media_capture->IsCapturingVideo()) [[unlikely]]
  {
    if (s_media_capture->GetVideoFPS() != GetThrottleFrequency()) [[unlikely]]
    {
      const std::string next_capture_path = s_media_capture->GetNextCapturePath();
      INFO_LOG("Video frame rate changed, switching to new capture file {}", Path::GetFileName(next_capture_path));

      const bool was_capturing_audio = s_media_capture->IsCapturingAudio();
      StopMediaCapture();
      if (StartMediaCapture(std::move(next_capture_path), true, was_capturing_audio) &&
          !g_gpu->SendDisplayToMediaCapture(s_media_capture.get())) [[unlikely]]
      {
        StopMediaCapture();
      }
    }
    else
    {
      if (!g_gpu->SendDisplayToMediaCapture(s_media_capture.get())) [[unlikely]]
        StopMediaCapture();
    }
  }
#endif""",
)
replace_once(
    root / "src/core/system.cpp",
    """static std::string_view GetCaptureTypeForMessage(bool capture_video, bool capture_audio)
{
  return capture_video ? (capture_audio ? TRANSLATE_SV("System", "capturing audio and video") :
                                          TRANSLATE_SV("System", "capturing video")) :
                         TRANSLATE_SV("System", "capturing audio");
}

MediaCapture* System::GetMediaCapture()""",
    """#ifndef __ANDROID__
static std::string_view GetCaptureTypeForMessage(bool capture_video, bool capture_audio)
{
  return capture_video ? (capture_audio ? TRANSLATE_SV("System", "capturing audio and video") :
                                          TRANSLATE_SV("System", "capturing video")) :
                         TRANSLATE_SV("System", "capturing audio");
}

MediaCapture* System::GetMediaCapture()""",
)
replace_once(
    root / "src/core/system.cpp",
    """  Host::OnMediaCaptureStopped();
}

std::string System::GetGameSaveStateFileName""",
    """  Host::OnMediaCaptureStopped();
}
#endif // !__ANDROID__

std::string System::GetGameSaveStateFileName""",
)
replace_once(
    root / "src/core/system.cpp",
    """  // Shorter because no confirm messages.
  Error::SetStringView(error, "Missing SBI file.", "The selected game requires a SBI file to run properly.");""",
    """  // Shorter because no confirm messages.
  Error::SetStringFmt(error, "Missing SBI file. The selected game requires an SBI file to run properly.");""",
)

# The pinned Android branch references an Android EGL subclass which was omitted
# from the GPL archive. Generate the platform implementation and compile it only
# for Android, preserving the base EGL lifecycle and shared-context behavior.
(root / "src/util/opengl_context_egl_android.h").write_text("// SPDX-FileCopyrightText: 2026 XperiaPlayEmulador contributors\n// SPDX-License-Identifier: GPL-3.0\n\n#pragma once\n\n#include \"opengl_context_egl.h\"\n\n/// EGL context backed by Android's default display and an ANativeWindow surface.\nclass ContextEGLAndroid final : public OpenGLContextEGL\n{\npublic:\n  ContextEGLAndroid(const WindowInfo& wi);\n  ~ContextEGLAndroid() override;\n\n  static std::unique_ptr<OpenGLContext> Create(const WindowInfo& wi, std::span<const Version> versions_to_try,\n                                               Error* error);\n\n  std::unique_ptr<OpenGLContext> CreateSharedContext(const WindowInfo& wi, Error* error) override;\n\nprotected:\n  EGLDisplay GetPlatformDisplay(Error* error) override;\n  EGLSurface CreatePlatformSurface(EGLConfig config, void* win, Error* error) override;\n};\n")
(root / "src/util/opengl_context_egl_android.cpp").write_text("// SPDX-FileCopyrightText: 2026 XperiaPlayEmulador contributors\n// SPDX-License-Identifier: GPL-3.0\n\n#include \"opengl_context_egl_android.h\"\n\n#include \"common/error.h\"\n#include \"common/log.h\"\n\n#include <android/native_window.h>\n\nLog_SetChannel(OpenGLContext);\n\nContextEGLAndroid::ContextEGLAndroid(const WindowInfo& wi) : OpenGLContextEGL(wi)\n{\n}\n\nContextEGLAndroid::~ContextEGLAndroid() = default;\n\nstd::unique_ptr<OpenGLContext> ContextEGLAndroid::Create(const WindowInfo& wi,\n                                                         std::span<const Version> versions_to_try, Error* error)\n{\n  std::unique_ptr<ContextEGLAndroid> context = std::make_unique<ContextEGLAndroid>(wi);\n  if (!context->Initialize(versions_to_try, error))\n    return nullptr;\n\n  return context;\n}\n\nstd::unique_ptr<OpenGLContext> ContextEGLAndroid::CreateSharedContext(const WindowInfo& wi, Error* error)\n{\n  std::unique_ptr<ContextEGLAndroid> context = std::make_unique<ContextEGLAndroid>(wi);\n  context->m_display = m_display;\n\n  if (!context->CreateContextAndSurface(m_version, m_context, false))\n  {\n    Error::SetStringView(error, \"Failed to create Android EGL shared context/surface\");\n    return nullptr;\n  }\n\n  return context;\n}\n\nEGLDisplay ContextEGLAndroid::GetPlatformDisplay(Error* error)\n{\n  // Android exposes its EGL display through EGL_DEFAULT_DISPLAY.\n  const EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);\n  if (display == EGL_NO_DISPLAY)\n  {\n    const EGLint err = eglGetError();\n    Error::SetStringFmt(error, \"eglGetDisplay(EGL_DEFAULT_DISPLAY) failed: {} (0x{:X})\", err, err);\n  }\n\n  return display;\n}\n\nEGLSurface ContextEGLAndroid::CreatePlatformSurface(EGLConfig config, void* win, Error* error)\n{\n  ANativeWindow* const window = static_cast<ANativeWindow*>(win);\n  if (!window)\n  {\n    Error::SetStringView(error, \"Android EGL window surface requested without an ANativeWindow\");\n    return EGL_NO_SURFACE;\n  }\n\n  // Match the native window buffer format to the selected EGL config without\n  // overriding the Java Surface's dimensions.\n  EGLint native_visual_id = 0;\n  if (eglGetConfigAttrib(m_display, config, EGL_NATIVE_VISUAL_ID, &native_visual_id))\n  {\n    const int result = ANativeWindow_setBuffersGeometry(window, 0, 0, native_visual_id);\n    if (result != 0)\n      WARNING_LOG(\"ANativeWindow_setBuffersGeometry() failed: {}\", result);\n  }\n  else\n  {\n    WARNING_LOG(\"eglGetConfigAttrib(EGL_NATIVE_VISUAL_ID) failed: 0x{:X}\", eglGetError());\n  }\n\n  const EGLSurface surface = eglCreateWindowSurface(m_display, config, window, nullptr);\n  if (surface == EGL_NO_SURFACE)\n  {\n    const EGLint err = eglGetError();\n    Error::SetStringFmt(error, \"eglCreateWindowSurface() failed: {} (0x{:X})\", err, err);\n  }\n\n  return surface;\n}\n")

replace_once(
    root / "src/util/CMakeLists.txt",
    "    if(ANDROID)\n      target_include_directories(util PRIVATE \"${CMAKE_SOURCE_DIR}/android/app/src/cpp\")\n    endif()",
    "    if(ANDROID)\n      target_sources(util PRIVATE\n        opengl_context_egl_android.cpp\n        opengl_context_egl_android.h\n      )\n      target_include_directories(util PRIVATE \"${CMAKE_SOURCE_DIR}/android/app/src/cpp\")\n    endif()",
)

print("Applied Android-only dependency and SoundTouch API adjustments to pinned DuckStation source.")
