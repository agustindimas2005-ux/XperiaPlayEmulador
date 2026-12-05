
#include <jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>

#include <sys/resource.h>
#include <dlfcn.h>

#include <string>
#include <atomic>
#include <thread>
#include <chrono>
#include <algorithm>
#include <mutex>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>
#include <iterator>

#include "audio_engine.h"
#include "gles_renderer.h"

struct retro_game_info {
    const char *path;
    const void *data;
    size_t size;
    const char *meta;
};

struct retro_variable {
    const char *key;
    const char *value;
};

struct retro_game_geometry {
    unsigned base_width;
    unsigned base_height;
    unsigned max_width;
    unsigned max_height;
    float aspect_ratio;
};

struct retro_system_timing {
    double fps;
    double sample_rate;
};

struct retro_system_av_info {
    retro_game_geometry geometry;
    retro_system_timing timing;
};

typedef bool (*retro_environment_t)(unsigned cmd, void *data);
typedef void (*retro_video_refresh_t)(
    const void *data,
    unsigned width,
    unsigned height,
    size_t pitch
);
typedef void (*retro_audio_sample_t)(int16_t left, int16_t right);
typedef size_t (*retro_audio_sample_batch_t)(
    const int16_t *data,
    size_t frames
);
typedef void (*retro_input_poll_t)(void);
typedef int16_t (*retro_input_state_t)(
    unsigned port,
    unsigned device,
    unsigned index,
    unsigned id
);


typedef void (*retro_hw_context_reset_t)(void);
typedef uintptr_t (*retro_hw_get_current_framebuffer_t)(void);
typedef void* (*retro_hw_get_proc_address_t)(const char*);
enum retro_hw_context_type { RETRO_HW_CONTEXT_NONE=0, RETRO_HW_CONTEXT_OPENGL=1, RETRO_HW_CONTEXT_OPENGLES2=2, RETRO_HW_CONTEXT_OPENGL_CORE=3, RETRO_HW_CONTEXT_OPENGLES3=4, RETRO_HW_CONTEXT_OPENGLES_VERSION=5 };
struct retro_hw_render_callback {
    retro_hw_context_type context_type;
    retro_hw_context_reset_t context_reset;
    retro_hw_get_current_framebuffer_t get_current_framebuffer;
    retro_hw_get_proc_address_t get_proc_address;
    bool depth;
    bool stencil;
    bool bottom_left_origin;
    unsigned version_major;
    unsigned version_minor;
    bool cache_context;
    retro_hw_context_reset_t context_destroy;
    bool debug_context;
};
static constexpr unsigned RETRO_ENVIRONMENT_SET_HW_RENDER = 14;
static constexpr unsigned RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER = 56;
static const void* const RETRO_HW_FRAME_BUFFER_VALID = reinterpret_cast<const void*>(static_cast<intptr_t>(-1));

static ANativeWindow* emulatorWindow = nullptr;
static std::mutex windowMutex;
static std::atomic<bool> controllerChangePending{true};

static std::atomic<bool> isRunning(false);
static std::atomic<bool> analogModeEnabled(true);
static std::atomic<bool> activeAnalogMode(true);
static std::atomic<bool> analogModeApplied(false);
static std::atomic<int> ps1ColorDepth{24};
static std::atomic<bool> neonEnhancementEnabled(false);
static std::atomic<bool> neonEnhancementAvailable(false);
static std::atomic<int> internalResolutionScale{1};
static retro_hw_render_callback hwRenderCallback{};
static std::atomic<bool> hwRenderActive{false};
static std::atomic<unsigned> shaderFlags(0);
static std::atomic<unsigned> aspectRatioMode(0);
static std::atomic<bool> aspectRedrawPending(false);
static std::atomic<bool> stateRedrawPending(false);
static bool glesRendererReady = false;
static std::atomic<bool> varUpdated(true);

static int16_t joypadState[16] = {0};
static int16_t analogState[2][2] = {
    {0, 0},
    {0, 0}
};

static unsigned pixelFormat = 0;
static unsigned lastW = 0;
static unsigned lastH = 0;

static std::string gSaveDir = "/data/local/tmp";
static std::string lastStatusMsg = "Iniciando...";

static void (*fnSetDevice)(unsigned, unsigned) = nullptr;

// SwanStation usa RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 0) para DualShock.
static constexpr unsigned RETRO_DEVICE_JOYPAD = 1;
static constexpr unsigned RETRO_DEVICE_SWAN_DUALSHOCK = 5;

static void applyControllerDevice() {
    if (!fnSetDevice) return;
    const bool useAnalog = analogModeEnabled.load(std::memory_order_relaxed);
    fnSetDevice(
        0,
        useAnalog ? RETRO_DEVICE_SWAN_DUALSHOCK : RETRO_DEVICE_JOYPAD
    );
    activeAnalogMode.store(useAnalog, std::memory_order_relaxed);
    analogModeApplied.store(true, std::memory_order_release);
}

static std::atomic<int> pendingStateCommand{0};
static std::mutex statePathMutex;
static std::string pendingStatePath;


// ---------------------------------------------------------
// LIBRETRO ENVIRONMENT
// ---------------------------------------------------------

static uintptr_t hw_get_current_framebuffer() {
    const GLuint fbo = gGlesRenderer.hardwareFramebuffer(internalResolutionScale.load(std::memory_order_relaxed));
    if (!fbo) __android_log_print(ANDROID_LOG_ERROR, "XperiaEmu", "Could not allocate SwanStation hardware framebuffer");
    return static_cast<uintptr_t>(fbo);
}
static void* hw_get_proc_address(const char* symbol) {
    return symbol ? reinterpret_cast<void*>(eglGetProcAddress(symbol)) : nullptr;
}
static void destroy_hardware_context() {
    if (hwRenderActive.exchange(false, std::memory_order_acq_rel) && hwRenderCallback.context_destroy)
        hwRenderCallback.context_destroy();
    hwRenderCallback = {};
}

static bool core_environment(unsigned cmd, void *data) {

    unsigned baseCmd = cmd & ~0x10000;

    if (baseCmd == RETRO_ENVIRONMENT_SET_HW_RENDER && data) {
        auto* callback = static_cast<retro_hw_render_callback*>(data);
        const bool supported = callback->context_type == RETRO_HW_CONTEXT_OPENGLES3 ||
            (callback->context_type == RETRO_HW_CONTEXT_OPENGLES_VERSION &&
             callback->version_major == 3 && callback->version_minor == 0);
        if (!supported || !glesRendererReady) {
            __android_log_print(ANDROID_LOG_ERROR, "XperiaEmu", "Unsupported Libretro HW context type=%d GLES-ready=%d",
                                static_cast<int>(callback->context_type), glesRendererReady ? 1 : 0);
            return false;
        }
        // Preserve context_reset/context_destroy supplied by the core. The frontend
        // only provides framebuffer and GL symbol access callbacks.
        if (!callback->context_reset)
            return false;
        callback->get_current_framebuffer = hw_get_current_framebuffer;
        callback->get_proc_address = hw_get_proc_address;
        callback->depth = true;
        callback->stencil = true;
        callback->bottom_left_origin = true;
        callback->cache_context = false;
        hwRenderCallback = *callback;
        hwRenderActive.store(true, std::memory_order_release);
        callback->context_reset();
        return true;
    }
    if (baseCmd == RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER && data) {
        *static_cast<unsigned*>(data) = RETRO_HW_CONTEXT_OPENGLES_VERSION;
        return true;
    }

    // RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME
    if (baseCmd == 3 && data) {
        *static_cast<bool*>(data) = true;
        return true;
    }

    // Directorios de sistema y guardado. SET_SYSTEM_AV_INFO (32) NO es
    // un directorio: recibe una estructura retro_system_av_info. Tratarlo
    // como const char** corrompía geometry/timing cuando SwanStation cambiaba
    // la resolución interna en caliente.
    if ((baseCmd == 9 || baseCmd == 31) && data) {
        *static_cast<const char**>(data) = gSaveDir.c_str();
        return true;
    }

    // El core usa este callback al cambiar la resolución interna para
    // comunicar los nuevos límites del framebuffer. El FBO se recrea
    // perezosamente en hw_get_current_framebuffer() con la escala actual.
    if (baseCmd == 32 && data) {
        const auto* avInfo = static_cast<const retro_system_av_info*>(data);
        __android_log_print(ANDROID_LOG_INFO, "XperiaEmu",
                            "SET_SYSTEM_AV_INFO: base=%ux%u max=%ux%u",
                            avInfo->geometry.base_width, avInfo->geometry.base_height,
                            avInfo->geometry.max_width, avInfo->geometry.max_height);
        return true;
    }

    // SET_GEOMETRY (37) actualiza el tamaño/aspecto base sin recrear el
    // contexto gráfico. El tamaño máximo del FBO no cambia en esta ruta.
    if (baseCmd == 37 && data)
        return true;

    // RETRO_ENVIRONMENT_SET_PIXEL_FORMAT
    if (baseCmd == 10 && data) {
        pixelFormat = *static_cast<unsigned*>(data);
        return true;
    }

    // RETRO_ENVIRONMENT_GET_VARIABLE
    if (baseCmd == 15 && data) {

        auto* var = static_cast<retro_variable*>(data);

        if (!var->key) {
            var->value = nullptr;
            return false;
        }

        if (strcmp(var->key, "swanstation_GPU_Renderer") == 0) {
            var->value = "OpenGL";
            return true;
        }
        if (strcmp(var->key, "swanstation_GPU_TrueColor") == 0) {
            var->value = ps1ColorDepth.load(std::memory_order_relaxed) == 16 ? "false" : "true";
            return true;
        }
        if (strcmp(var->key, "swanstation_GPU_UseSoftwareRendererForReadbacks") == 0) {
            // Corrige efectos de framebuffer y texturas corruptas en juegos
            // que leen VRAM mientras se usa el renderizador OpenGL por hardware.
            // El core aplica esta opción al inicializar el motor.
            var->value = "true";
            return true;
        }
        if (strcmp(var->key, "swanstation_GPU_ResolutionScale") == 0) {
            static thread_local char scaleValue[2];
            const int scale = std::clamp(internalResolutionScale.load(std::memory_order_relaxed), 1, 5);
            scaleValue[0] = static_cast<char>('0' + scale);
            scaleValue[1] = '\0';
            var->value = scaleValue;
            return true;
        }

        // Tipo de mando.
        if (
            strcmp(
                var->key,
                "pcsx_rearmed_pad1type"
            ) == 0
        ) {
            // PCSX-ReARMed distingue "analog" (mando analógico genérico)
            // de "dualshock" (DualShock con sticks analógicos). Para esta
            // opción necesitamos seleccionar explícitamente DualShock.
            var->value =
                analogModeEnabled.load(std::memory_order_relaxed) ? "dualshock" : "standard";

            return true;
        }

        // Salida de color RGB32.
        if (
            strcmp(
                var->key,
                "pcsx_rearmed_rgb32_output"
            ) == 0
        ) {
            var->value =
                ps1ColorDepth.load(std::memory_order_relaxed) == 16 ? "disabled" : "enabled";

            return true;
        }

        // Resolución mejorada NEON 2X: solo disponible si el core
        // registró esta opción (GPU NEON presente en la compilación).
        if (
            strcmp(
                var->key,
                "pcsx_rearmed_neon_enhancement_enable"
            ) == 0 && neonEnhancementAvailable.load()
        ) {
            var->value =
                neonEnhancementEnabled ? "enabled" : "disabled";
            return true;
        }

        // Perfil de compatibilidad para Enhanced Resolution 2X:
        // desactivar el speed hack de omitir el render principal y activar
        // Texture Fixup para corregir coordenadas/texturas en el framebuffer 2X.
        if (strcmp(var->key, "pcsx_rearmed_neon_enhancement_no_main") == 0) {
            var->value = "disabled";
            return true;
        }
        if (strcmp(var->key, "pcsx_rearmed_neon_enhancement_tex_adj_v2") == 0) {
            var->value = "enabled";
            return true;
        }

        var->value = nullptr;
        return false;
    }

    // RETRO_ENVIRONMENT_SET_VARIABLES
    if (baseCmd == 16 && data) {
        auto* variables = static_cast<retro_variable*>(data);
        bool foundEnhancedResolution = false;
        // Lista terminada en key == nullptr según la API Libretro.
        for (size_t i = 0; i < 512 && variables[i].key; ++i) {
            if (strcmp(
                    variables[i].key,
                    "pcsx_rearmed_neon_enhancement_enable"
                ) == 0) {
                foundEnhancedResolution = true;
                break;
            }
        }
        neonEnhancementAvailable.store(foundEnhancedResolution);
        return true;
    }

    // RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE
    if (baseCmd == 17 && data) {
        *static_cast<bool*>(data) =
            varUpdated.exchange(false);

        return true;
    }

    // RETRO_ENVIRONMENT_GET_INPUT_BITMASKS
    if (baseCmd == 24 && data) {
        *static_cast<uint64_t*>(data) =
            (1 << 1) | (1 << 5);

        return true;
    }

    return false;
}



// ---------------------------------------------------------
// VIDEO
// ---------------------------------------------------------

static void core_video_refresh(
    const void *data,
    unsigned width,
    unsigned height,
    size_t pitch
) {

    std::lock_guard<std::mutex> lock(windowMutex);

    if (!emulatorWindow)
        return;

    if (data == RETRO_HW_FRAME_BUFFER_VALID && hwRenderActive.load(std::memory_order_acquire)) {
        if (glesRendererReady && gGlesRenderer.presentHardwareFrame(
                width, height,
                shaderFlags.load(std::memory_order_relaxed),
                aspectRatioMode.load(std::memory_order_relaxed)))
            return;
        __android_log_print(ANDROID_LOG_ERROR, "XperiaEmu", "Failed to present Libretro hardware frame");
        return;
    }

    if (!data || width == 0 || height == 0)
        return;


    // Presentación GPU. FXAA se ejecuta en OpenGL ES, nunca en el bucle CPU.
    if (glesRendererReady) {
        if (gGlesRenderer.render(
                data, width, height, pitch, pixelFormat,
                shaderFlags.load(std::memory_order_relaxed),
                aspectRatioMode.load(std::memory_order_relaxed))) {
            return;
        }

        // Si EGL pierde la Surface o falla el swap, liberar el contexto y
        // volver a la presentación nativa para no dejar la pantalla congelada.
        __android_log_print(ANDROID_LOG_ERROR, "XperiaEmu",
                            "OpenGL ES falló; se activa la salida nativa de respaldo");
        destroy_hardware_context();
        gGlesRenderer.shutdown();
        glesRendererReady = false;
        // Conservar la preferencia FXAA del usuario aunque se active el respaldo nativo.
    }

    if (width != lastW || height != lastH) {

        ANativeWindow_setBuffersGeometry(
            emulatorWindow,
            width,
            height,
            WINDOW_FORMAT_RGBA_8888
        );

        lastW = width;
        lastH = height;
    }

    ANativeWindow_Buffer buffer;

    if (
        ANativeWindow_lock(
            emulatorWindow,
            &buffer,
            nullptr
        ) == 0
    ) {

        uint32_t* dst =
            static_cast<uint32_t*>(buffer.bits);

        const uint8_t* srcRow =
            static_cast<const uint8_t*>(data);

        unsigned copyW = std::min(
            width,
            static_cast<unsigned>(buffer.width)
        );

        unsigned copyH = std::min(
            height,
            static_cast<unsigned>(buffer.height)
        );

        for (unsigned y = 0; y < copyH; y++) {

            uint32_t* dstRow =
                dst + y * buffer.stride;

            if (pixelFormat == 2) {

                // RGB565.
                const uint16_t* src =
                    reinterpret_cast<const uint16_t*>(
                        srcRow + y * pitch
                    );

                for (unsigned x = 0; x < copyW; x++) {

                    uint16_t p = src[x];

                    // WINDOW_FORMAT_RGBA_8888 en little-endian: AABBGGRR.
                    // RGB565 de Libretro: R está en los 5 bits altos.
                    dstRow[x] =
                        0xFF000000 |
                        (((p & 0x1F) * 255 / 31) << 16) |
                        ((((p >> 5) & 0x3F) * 255 / 63) << 8) |
                        (((p >> 11) & 0x1F) * 255 / 31);
                }

            } else if (pixelFormat == 1) {

                // XRGB8888.
                const uint32_t* src =
                    reinterpret_cast<const uint32_t*>(
                        srcRow + y * pitch
                    );

                for (unsigned x = 0; x < copyW; x++) {

                    uint32_t p = src[x];

                    dstRow[x] =
                        0xFF000000 |
                        ((p & 0xFF) << 16) |
                        (((p >> 8) & 0xFF) << 8) |
                        ((p >> 16) & 0xFF);
                }

            } else {

                // Formato RGB de 15 bits.
                const uint16_t* src =
                    reinterpret_cast<const uint16_t*>(
                        srcRow + y * pitch
                    );

                for (unsigned x = 0; x < copyW; x++) {

                    uint16_t p = src[x];

                    // 0RGB1555: R en bits 10-14, G en 5-9 y B en 0-4.
                    dstRow[x] =
                        0xFF000000 |
                        (((p & 0x1F) * 255 / 31) << 16) |
                        ((((p >> 5) & 0x1F) * 255 / 31) << 8) |
                        (((p >> 10) & 0x1F) * 255 / 31);
                }
            }
        }


        ANativeWindow_unlockAndPost(emulatorWindow);
    }
}


// ---------------------------------------------------------
// AUDIO
// ---------------------------------------------------------

static void core_audio_sample(int16_t l, int16_t r) {
    audioPushSample(l, r);
}

static size_t core_audio_sample_batch(const int16_t* d, size_t f) {
    return audioPushSamples(d, f);
}


// ---------------------------------------------------------
// INPUT
// ---------------------------------------------------------

static void core_input_poll() {
}

static int16_t core_input_state(
    unsigned p,
    unsigned dev,
    unsigned idx,
    unsigned id
) {

    if (p != 0) {
        return 0;
    }

    if (dev == 1 && id < 16) {
        return joypadState[id];
    }

    if (dev == 5 && idx < 2 && id < 2) {
        return analogState[idx][id];
    }

    return 0;
}


// ---------------------------------------------------------
// JNI: ESTADO DEL CORE
// ---------------------------------------------------------

extern "C"
JNIEXPORT jstring JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_getCoreStatus(
    JNIEnv* env,
    jobject
) {

    return env->NewStringUTF(
        lastStatusMsg.c_str()
    );
}


// ---------------------------------------------------------
// JNI: MODO ANALOGICO
// ---------------------------------------------------------

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setAnalogMode(
    JNIEnv*,
    jobject,
    jboolean enabled
) {

    analogModeEnabled = (enabled == JNI_TRUE);
    varUpdated = true;
    controllerChangePending.store(true, std::memory_order_release);
}

extern "C"
JNIEXPORT jboolean JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_getAnalogMode(
    JNIEnv*, jobject
) {
    return analogModeEnabled.load(std::memory_order_relaxed) ? JNI_TRUE : JNI_FALSE;
}



// ---------------------------------------------------------
// JNI: RESOLUCIÓN MEJORADA NEON 2X
// ---------------------------------------------------------

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setInternalResolutionScale(
    JNIEnv*, jobject, jint scale
) {
    internalResolutionScale.store(std::clamp(static_cast<int>(scale), 1, 5), std::memory_order_relaxed);
    varUpdated.store(true, std::memory_order_release);
}

extern "C"
JNIEXPORT jboolean JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_isEnhancedResolutionAvailable(
    JNIEnv*, jobject
) {
    return neonEnhancementAvailable.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setEnhancedResolution(
    JNIEnv*, jobject, jboolean enabled
) {
    // Se puede fijar antes de que el core registre sus opciones; si el core
    // soporta NEON, leerá el valor durante retro_load_game().
    neonEnhancementEnabled.store(enabled == JNI_TRUE);
    varUpdated.store(true);
}

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setAudioEqBand(JNIEnv*, jobject, jint band, jfloat gainDb) {
    audioSetEqBand(static_cast<int>(band), gainDb);
}

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setAudioLimiterEnabled(JNIEnv*, jobject, jboolean enabled) {
    audioSetLimiter(enabled == JNI_TRUE);
}

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setShaderFlags(JNIEnv*, jobject, jint flags) {
    shaderFlags.store(static_cast<unsigned>(flags) & 0x3FFFu, std::memory_order_relaxed);
}

// JNI: relación de aspecto: 0=4:3, 1=16:9, 2=ajustar a pantalla completa.
extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setAspectRatioMode(JNIEnv*, jobject, jint mode) {
    aspectRatioMode.store(static_cast<unsigned>(mode < 0 ? 0 : (mode > 2 ? 2 : mode)),
                          std::memory_order_relaxed);
    aspectRedrawPending.store(true, std::memory_order_release);
}

// ---------------------------------------------------------
// JNI: PROFUNDIDAD DE COLOR PS1
// 16-bit = color PS1 estándar con dithering.
// 24-bit = True Color (8 bits por canal).
// 32-bit = salida XRGB8888 (24 RGB + 8 bits de relleno); SwanStation
// mantiene la misma precisión RGB visible que el modo 24-bit.
// ---------------------------------------------------------

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setPS1ColorDepth(
    JNIEnv*, jobject, jint depth
) {
    const int accepted = (depth == 16 || depth == 24 || depth == 32) ? depth : 24;
    ps1ColorDepth.store(accepted, std::memory_order_relaxed);
    varUpdated.store(true, std::memory_order_release);
}

// Compatibilidad JNI con versiones antiguas de la interfaz.
extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setRGB32Output(
    JNIEnv*, jobject, jboolean enabled
) {
    ps1ColorDepth.store(enabled == JNI_TRUE ? 24 : 16, std::memory_order_relaxed);
    varUpdated.store(true, std::memory_order_release);
}


extern "C"
JNIEXPORT jboolean JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_requestStateOperation(
    JNIEnv* env, jobject, jstring path, jint operation
) {
    if (!isRunning || (operation != 1 && operation != 2) || !path) return JNI_FALSE;
    const char* chars = env->GetStringUTFChars(path, nullptr);
    if (!chars) return JNI_FALSE;
    {
        std::lock_guard<std::mutex> lock(statePathMutex);
        pendingStatePath = chars;
    }
    env->ReleaseStringUTFChars(path, chars);
    pendingStateCommand.store(operation, std::memory_order_release);
    return JNI_TRUE;
}

extern "C"
JNIEXPORT jboolean JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_requestGameReset(JNIEnv*, jobject) {
    if (!isRunning) return JNI_FALSE;
    pendingStateCommand.store(3, std::memory_order_release);
    return JNI_TRUE;
}

// ---------------------------------------------------------
// INICIO DEL CORE
// ---------------------------------------------------------

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_startEmulatorCore(
    JNIEnv* env,
    jobject,
    jobject surface,
    jstring romPath,
    jstring coreLibPath,
    jstring saveDir,
    jstring autoStatePath
) {

    setpriority(PRIO_PROCESS, 0, -16);

    const char* rom =
        env->GetStringUTFChars(romPath, nullptr);

    const char* corePath =
        env->GetStringUTFChars(coreLibPath, nullptr);

    const char* sDir =
        env->GetStringUTFChars(saveDir, nullptr);

    const char* autoState =
        env->GetStringUTFChars(autoStatePath, nullptr);
    const std::string autoStateFile = autoState ? autoState : "";

    gSaveDir = sDir;

    {
        std::lock_guard<std::mutex> lock(windowMutex);

        emulatorWindow =
            ANativeWindow_fromSurface(env, surface);

        lastW = 0;
        lastH = 0;
    }

    // EGL se crea en el mismo hilo que ejecutará retro_run y el callback de vídeo.
    glesRendererReady = gGlesRenderer.init(emulatorWindow);
    if (!glesRendererReady) {
        __android_log_print(ANDROID_LOG_ERROR, "XperiaEmu",
                            "OpenGL ES no pudo inicializarse; se usará la salida nativa de respaldo");
    }

    audioResetQueue();
    neonEnhancementAvailable.store(false);
    analogModeApplied.store(false, std::memory_order_release);
    isRunning = true;

    if (!initOpenSL()) {
        lastStatusMsg = "Error al iniciar audio";
        shutdownOpenSL();
        isRunning = false;
        { std::lock_guard<std::mutex> lock(windowMutex); if (glesRendererReady) { gGlesRenderer.shutdown(); glesRendererReady = false; } if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }
        env->ReleaseStringUTFChars(romPath, rom);
        env->ReleaseStringUTFChars(coreLibPath, corePath);
        env->ReleaseStringUTFChars(saveDir, sDir);
        if (autoState) env->ReleaseStringUTFChars(autoStatePath, autoState);
        return;
    }

    void* handle = dlopen(
        corePath,
        RTLD_LAZY
    );

    if (!handle) {
        const char* loaderError = dlerror();
        const std::string detail = loaderError ? loaderError : "causa desconocida";
        __android_log_print(ANDROID_LOG_ERROR, "XperiaEmu",
                            "dlopen(%s) falló: %s", corePath, detail.c_str());
        lastStatusMsg = "Error motor: " + detail;
        isRunning = false;

        shutdownOpenSL();
        { std::lock_guard<std::mutex> lock(windowMutex); if (glesRendererReady) { gGlesRenderer.shutdown(); glesRendererReady = false; } if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }

        env->ReleaseStringUTFChars(romPath, rom);
        env->ReleaseStringUTFChars(coreLibPath, corePath);
        env->ReleaseStringUTFChars(saveDir, sDir);
        if (autoState) env->ReleaseStringUTFChars(autoStatePath, autoState);

        return;
    }

    auto retro_init =
        (void (*)(void))dlsym(handle, "retro_init");

    auto retro_deinit =
        (void (*)(void))dlsym(handle, "retro_deinit");

    auto retro_set_environment =
        (void (*)(retro_environment_t))
        dlsym(handle, "retro_set_environment");

    auto retro_set_video_refresh =
        (void (*)(retro_video_refresh_t))
        dlsym(handle, "retro_set_video_refresh");

    auto retro_set_audio_sample =
        (void (*)(retro_audio_sample_t))
        dlsym(handle, "retro_set_audio_sample");

    auto retro_set_audio_sample_batch =
        (void (*)(retro_audio_sample_batch_t))
        dlsym(handle, "retro_set_audio_sample_batch");

    auto retro_set_input_poll =
        (void (*)(retro_input_poll_t))
        dlsym(handle, "retro_set_input_poll");

    auto retro_set_input_state =
        (void (*)(retro_input_state_t))
        dlsym(handle, "retro_set_input_state");

    auto retro_load_game =
        (bool (*)(const struct retro_game_info*))
        dlsym(handle, "retro_load_game");

    auto retro_unload_game =
        (void (*)(void))
        dlsym(handle, "retro_unload_game");

    auto retro_run =
        (void (*)(void))
        dlsym(handle, "retro_run");

    auto retro_reset = (void (*)(void))dlsym(handle, "retro_reset");
    auto retro_serialize_size = (size_t (*)(void))dlsym(handle, "retro_serialize_size");
    auto retro_serialize = (bool (*)(void*, size_t))dlsym(handle, "retro_serialize");
    auto retro_unserialize = (bool (*)(const void*, size_t))dlsym(handle, "retro_unserialize");

    auto retro_get_system_av_info =
        (void (*)(retro_system_av_info*))
        dlsym(handle, "retro_get_system_av_info");

    fnSetDevice =
        (void (*)(unsigned, unsigned))
        dlsym(handle, "retro_set_controller_port_device");

    // Verificar los símbolos obligatorios antes de invocar el core.
    if (!retro_init ||
        !retro_set_environment ||
        !retro_set_video_refresh ||
        !retro_set_audio_sample ||
        !retro_set_audio_sample_batch ||
        !retro_set_input_poll ||
        !retro_set_input_state ||
        !retro_load_game ||
        !retro_run) {
        lastStatusMsg = "Core incompleto";
        isRunning = false;
        dlclose(handle);
        shutdownOpenSL();
        { std::lock_guard<std::mutex> lock(windowMutex); if (glesRendererReady) { gGlesRenderer.shutdown(); glesRendererReady = false; } if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }
        env->ReleaseStringUTFChars(romPath, rom);
        env->ReleaseStringUTFChars(coreLibPath, corePath);
        env->ReleaseStringUTFChars(saveDir, sDir);
        return;
    }

    // Registrar callbacks.
    retro_set_environment(core_environment);
    retro_set_video_refresh(core_video_refresh);
    retro_set_audio_sample(core_audio_sample);
    retro_set_audio_sample_batch(core_audio_sample_batch);
    retro_set_input_poll(core_input_poll);
    retro_set_input_state(core_input_state);

    // Inicializar core. Las llamadas de selección de mando se ejecutan
    // únicamente en el hilo del core, nunca desde el hilo de interfaz.
    retro_init();
    applyControllerDevice();
    controllerChangePending.store(false, std::memory_order_release);

    struct retro_game_info gameInfo = {
        rom,
        nullptr,
        0,
        nullptr
    };

    if (
        retro_load_game &&
        retro_load_game(&gameInfo)
    ) {

        // retro_load_game() puede reinicializar el dispositivo de entrada.
        // Volver a fijarlo después de cargar el juego para que el DualShock
        // quede realmente seleccionado y no solo marcado como activo en la UI.
        applyControllerDevice();

        // Restaurar el guardado automático antes del primer fotograma visible.
        if (!autoStateFile.empty() && retro_serialize_size && retro_unserialize) {
            std::ifstream autoIn(autoStateFile, std::ios::binary | std::ios::ate);
            const size_t autoSize = retro_serialize_size();
            if (autoIn && autoSize > 0 &&
                static_cast<std::streamoff>(autoIn.tellg()) == static_cast<std::streamoff>(autoSize)) {
                std::vector<uint8_t> autoStateData(autoSize);
                autoIn.seekg(0, std::ios::beg);
                autoIn.read(reinterpret_cast<char*>(autoStateData.data()), static_cast<std::streamsize>(autoStateData.size()));
                if (autoIn && retro_unserialize(autoStateData.data(), autoStateData.size())) {
                    lastStatusMsg = "OK: Juego ejecutándose (guardado automático restaurado)";
                } else {
                    lastStatusMsg = "OK: Juego ejecutándose";
                }
            } else {
                lastStatusMsg = "OK: Juego ejecutándose";
            }
        } else {
            lastStatusMsg = "OK: Juego ejecutándose";
        }

        // Usar el reloj real que anuncia el core: PCSX-ReARMed informa
        // 60 Hz para NTSC y 50 Hz para PAL. No forzar 60 Hz a todos los juegos.
        double targetFps = 60.0;
        if (retro_get_system_av_info) {
            retro_system_av_info avInfo{};
            retro_get_system_av_info(&avInfo);
            if (avInfo.timing.fps >= 40.0 && avInfo.timing.fps <= 75.0) {
                targetFps = avInfo.timing.fps;
            }
        }

        const auto frameDuration =
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(1.0 / targetFps));

        auto nextFrameTime = std::chrono::steady_clock::now();

        while (isRunning) {
            // Aplicar los comandos de estado ANTES de ejecutar el siguiente
            // fotograma. Así una carga restaura el estado y ese mismo ciclo
            // de retro_run puede presentar inmediatamente la imagen restaurada,
            // incluso cuando el usuario dejó el juego en pausa.
            if (controllerChangePending.exchange(false, std::memory_order_acq_rel)) {
                applyControllerDevice();
            }

            const int command = pendingStateCommand.exchange(0, std::memory_order_acq_rel);
            if (command == 1 || command == 2 || command == 4) {
                std::string path;
                {
                    std::lock_guard<std::mutex> lock(statePathMutex);
                    path = pendingStatePath;
                }
                const size_t stateSize = retro_serialize_size ? retro_serialize_size() : 0;
                if (command == 1 || command == 4) {
                    if (stateSize && retro_serialize && !path.empty()) {
                        std::vector<uint8_t> state(stateSize);
                        if (retro_serialize(state.data(), state.size())) {
                            const std::string tempPath = path + ".tmp";
                            std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
                            if (out) {
                                out.write(reinterpret_cast<const char*>(state.data()), static_cast<std::streamsize>(state.size()));
                                out.close();
                                if (out && std::rename(tempPath.c_str(), path.c_str()) == 0) {
                                    lastStatusMsg = "Estado guardado correctamente";
                                    stateRedrawPending.store(true, std::memory_order_release);
                                }
                                else {
                                    std::remove(tempPath.c_str());
                                    lastStatusMsg = "Error al escribir el estado";
                                }
                            } else lastStatusMsg = "No se pudo crear el archivo de guardado";
                        } else lastStatusMsg = "El core no pudo guardar el estado";
                    } else lastStatusMsg = "Este core no ofrece guardado rápido";
                    if (command == 4) isRunning = false;
                } else {
                    std::ifstream in(path, std::ios::binary | std::ios::ate);
                    if (stateSize && retro_unserialize && in &&
                        static_cast<std::streamoff>(in.tellg()) == static_cast<std::streamoff>(stateSize)) {
                        std::vector<uint8_t> state(stateSize);
                        in.seekg(0, std::ios::beg);
                        in.read(reinterpret_cast<char*>(state.data()), static_cast<std::streamsize>(state.size()));
                        if (in && retro_unserialize(state.data(), state.size())) {
                            lastStatusMsg = "Estado cargado correctamente";
                            stateRedrawPending.store(true, std::memory_order_release);
                        } else lastStatusMsg = "El archivo de estado no es compatible";
                    } else lastStatusMsg = "No existe un guardado rápido compatible";
                }
            } else if (command == 3) {
                // Recargar el título permite volver a consultar opciones del core
                // (por ejemplo RGB32) sin salir de la actividad Android.
                if (retro_unload_game && retro_load_game) {
                    retro_unload_game();
                    if (retro_load_game(&gameInfo)) {
                        applyControllerDevice();
                        lastStatusMsg = "Juego reiniciado y opciones recargadas";
                    } else {
                        lastStatusMsg = "No se pudo volver a cargar el juego";
                        isRunning = false;
                    }
                } else if (retro_reset) {
                    retro_reset();
                    lastStatusMsg = "Juego reiniciado";
                } else {
                    lastStatusMsg = "Este core no admite reinicio";
                }
            }

            // Ejecutar el siguiente fotograma después de procesar guardado,
            // carga o reinicio. La carga queda reflejada sin requerir que el
            // usuario pause y reanude manualmente el juego.
            if (isRunning) {
                retro_run();
            }

            // Si el core no emitió un fotograma nuevo (por ejemplo, en pausa),
            // redibujar la última textura, igual que en el arreglo de aspecto.
            const bool redrawAspect = aspectRedrawPending.exchange(false, std::memory_order_acq_rel);
            const bool redrawState = stateRedrawPending.exchange(false, std::memory_order_acq_rel);
            if (redrawAspect || redrawState) {
                std::lock_guard<std::mutex> frameLock(windowMutex);
                if (glesRendererReady && emulatorWindow && !hwRenderActive.load(std::memory_order_acquire)) {
                    gGlesRenderer.redraw(
                        shaderFlags.load(std::memory_order_relaxed),
                        aspectRatioMode.load(std::memory_order_relaxed));
                }
            }

            nextFrameTime += frameDuration;
            const auto now = std::chrono::steady_clock::now();

            if (nextFrameTime > now) {
                std::this_thread::sleep_until(nextFrameTime);
            } else if (now - nextFrameTime > frameDuration) {
                // Si el dispositivo perdió más de un frame, evitar acumular
                // retraso y ejecutar varios frames seguidos para "recuperar".
                nextFrameTime = now;
            }
        }

    } else {

        lastStatusMsg =
            std::string("Rechazado: ") + rom;
    }

    isRunning = false;
    analogModeApplied.store(false, std::memory_order_release);
    fnSetDevice = nullptr;
    destroy_hardware_context();
    { std::lock_guard<std::mutex> lock(windowMutex); if (glesRendererReady) { gGlesRenderer.shutdown(); glesRendererReady = false; } if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }

    if (retro_deinit) {
        retro_deinit();
    }

    dlclose(handle);

    shutdownOpenSL();

    env->ReleaseStringUTFChars(romPath, rom);
    env->ReleaseStringUTFChars(coreLibPath, corePath);
    env->ReleaseStringUTFChars(saveDir, sDir);
    if (autoState) env->ReleaseStringUTFChars(autoStatePath, autoState);
}


// ---------------------------------------------------------
// JNI: CONTROLES
// ---------------------------------------------------------

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendKeyEvent(
    JNIEnv*,
    jobject,
    jint k,
    jboolean p
) {

    if (k >= 0 && k < 16) {
        joypadState[k] = p ? 1 : 0;
    }
}

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendTouchpadEvent(
    JNIEnv*,
    jobject,
    jint id,
    jfloat x,
    jfloat y,
    jboolean t
) {

    if (id >= 0 && id < 2) {

        analogState[id][0] =
            t ? static_cast<int16_t>(x * 32767.0f) : 0;

        analogState[id][1] =
            t ? static_cast<int16_t>(y * 32767.0f) : 0;
    }
}

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendScreenTouch(
    JNIEnv*,
    jobject,
    jfloat,
    jfloat,
    jint
) {
}


// ---------------------------------------------------------
// DETENER CORE
// ---------------------------------------------------------

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_stopEmulatorCore(
    JNIEnv* env,
    jobject,
    jstring autoStatePath
) {
    if (!isRunning || !autoStatePath) return;
    const char* path = env->GetStringUTFChars(autoStatePath, nullptr);
    if (!path) {
        isRunning = false;
        return;
    }
    {
        std::lock_guard<std::mutex> lock(statePathMutex);
        pendingStatePath = path;
    }
    env->ReleaseStringUTFChars(autoStatePath, path);
    // El hilo del core serializa el estado entre fotogramas y se detiene
    // solo después de terminar de escribir el archivo temporal y renombrarlo.
    pendingStateCommand.store(4, std::memory_order_release);
}
