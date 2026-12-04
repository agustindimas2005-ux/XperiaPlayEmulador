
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
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>
#include <iterator>

#include "audio_engine.h"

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

static ANativeWindow* emulatorWindow = nullptr;
static std::mutex windowMutex;
static std::atomic<bool> controllerChangePending{true};

static std::atomic<bool> isRunning(false);
static std::atomic<bool> analogModeEnabled(true);
static std::atomic<bool> activeAnalogMode(true);
static std::atomic<bool> analogModeApplied(false);
static std::atomic<bool> rgb32OutputEnabled(true);
static std::atomic<bool> fxaaEnabled(false);
static std::atomic<bool> textureFixupEnabled(true);
static std::atomic<bool> neonEnhancementEnabled(false);
static std::vector<uint32_t> fxaaScratch;

static inline unsigned fxaaLuma(uint32_t p) {
    return (((p >> 16) & 0xff) * 77u + ((p >> 8) & 0xff) * 150u + (p & 0xff) * 29u) >> 8;
}

static void applyFxaa(uint32_t* pixels, unsigned width, unsigned height, unsigned stride) {
    if (!fxaaEnabled.load(std::memory_order_relaxed) || width < 3 || height < 3) return;
    const size_t count = static_cast<size_t>(width) * height;
    if (fxaaScratch.size() < count) fxaaScratch.resize(count);
    for (unsigned y = 0; y < height; ++y)
        std::memcpy(fxaaScratch.data() + static_cast<size_t>(y) * width,
                    pixels + static_cast<size_t>(y) * stride, width * sizeof(uint32_t));

    struct Color { float r, g, b; };
    const auto sample = [&](float fx, float fy) -> Color {
        fx = std::max(0.0f, std::min(fx, static_cast<float>(width - 1)));
        fy = std::max(0.0f, std::min(fy, static_cast<float>(height - 1)));
        const unsigned x0 = static_cast<unsigned>(fx), y0 = static_cast<unsigned>(fy);
        const unsigned x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
        const float tx = fx - x0, ty = fy - y0;
        const uint32_t p00 = fxaaScratch[static_cast<size_t>(y0) * width + x0];
        const uint32_t p10 = fxaaScratch[static_cast<size_t>(y0) * width + x1];
        const uint32_t p01 = fxaaScratch[static_cast<size_t>(y1) * width + x0];
        const uint32_t p11 = fxaaScratch[static_cast<size_t>(y1) * width + x1];
        const auto channel = [&](unsigned shift) {
            const float top = static_cast<float>((p00 >> shift) & 255u) * (1.0f - tx) +
                              static_cast<float>((p10 >> shift) & 255u) * tx;
            const float bottom = static_cast<float>((p01 >> shift) & 255u) * (1.0f - tx) +
                                 static_cast<float>((p11 >> shift) & 255u) * tx;
            return top * (1.0f - ty) + bottom * ty;
        };
        return {channel(16), channel(8), channel(0)};
    };
    const auto luma = [](const Color& c) {
        return (c.r * 0.299f + c.g * 0.587f + c.b * 0.114f) / 255.0f;
    };
    const auto mix = [](const Color& a, const Color& b, float t) -> Color {
        return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
    };

    for (unsigned y = 1; y + 1 < height; ++y) {
        for (unsigned x = 1; x + 1 < width; ++x) {
            const float px = static_cast<float>(x), py = static_cast<float>(y);
            const Color nw = sample(px - 1.0f, py - 1.0f), ne = sample(px + 1.0f, py - 1.0f);
            const Color sw = sample(px - 1.0f, py + 1.0f), se = sample(px + 1.0f, py + 1.0f);
            const Color center = sample(px, py);
            const float lnw = luma(nw), lne = luma(ne), lsw = luma(sw), lse = luma(se);
            const float lm = luma(center);
            const float lmin = std::min(lm, std::min(std::min(lnw, lne), std::min(lsw, lse)));
            const float lmax = std::max(lm, std::max(std::max(lnw, lne), std::max(lsw, lse)));
            if (lmax - lmin < std::max(0.0833f, lmax * 0.166f)) continue;

            float dx = -((lnw + lne) - (lsw + lse));
            float dy =  ((lnw + lsw) - (lne + lse));
            const float reduce = std::max((lnw + lne + lsw + lse) * 0.03125f, 1.0f / 128.0f);
            const float reciprocal = 1.0f / (std::min(std::fabs(dx), std::fabs(dy)) + reduce);
            dx = std::max(-8.0f, std::min(8.0f, dx * reciprocal));
            dy = std::max(-8.0f, std::min(8.0f, dy * reciprocal));

            const Color a1 = sample(px + dx * (-1.0f / 6.0f), py + dy * (-1.0f / 6.0f));
            const Color a2 = sample(px + dx * ( 1.0f / 6.0f), py + dy * ( 1.0f / 6.0f));
            const Color resultA = mix(a1, a2, 0.5f);
            const Color b1 = sample(px - dx * 0.5f, py - dy * 0.5f);
            const Color b2 = sample(px + dx * 0.5f, py + dy * 0.5f);
            const Color resultB = mix(resultA, mix(b1, b2, 0.5f), 0.5f);
            const float lb = luma(resultB);
            const Color result = (lb < lmin || lb > lmax) ? resultA : resultB;
            const unsigned rr = static_cast<unsigned>(std::max(0.0f, std::min(255.0f, result.r)));
            const unsigned rg = static_cast<unsigned>(std::max(0.0f, std::min(255.0f, result.g)));
            const unsigned rb = static_cast<unsigned>(std::max(0.0f, std::min(255.0f, result.b)));
            pixels[static_cast<size_t>(y) * stride + x] = 0xff000000u | (rr << 16) | (rg << 8) | rb;
        }
    }
}
static std::atomic<bool> neonEnhancementAvailable(false);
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

// PCSX-ReARMed no usa RETRO_DEVICE_ANALOG (5) directamente para seleccionar
// el mando: espera el subtipo PSE DualShock = RETRO_DEVICE_SUBCLASS(5, 1) = 517.
// Enviar 5 seleccionaba un tipo desconocido y el core podía dejar el puerto sin mando.
static constexpr unsigned RETRO_DEVICE_JOYPAD = 1;
static constexpr unsigned RETRO_DEVICE_PSE_DUALSHOCK = 517;

static void applyControllerDevice() {
    if (!fnSetDevice) return;
    const bool useAnalog = analogModeEnabled.load(std::memory_order_relaxed);
    fnSetDevice(
        0,
        useAnalog ? RETRO_DEVICE_PSE_DUALSHOCK : RETRO_DEVICE_JOYPAD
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

static bool core_environment(unsigned cmd, void *data) {

    unsigned baseCmd = cmd & ~0x10000;

    // RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME
    if (baseCmd == 3 && data) {
        *static_cast<bool*>(data) = true;
        return true;
    }

    // Directorios de guardado y sistema.
    if (
        (baseCmd == 9 || baseCmd == 31 || baseCmd == 32) &&
        data
    ) {
        *static_cast<const char**>(data) = gSaveDir.c_str();
        return true;
    }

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

        // Texture Fixup oficial de PCSX-ReARMed para Enhanced Resolution.
        // Solo tiene efecto si la versión del core descargada incluye esta opción.
        if (strcmp(var->key, "pcsx_rearmed_neon_enhancement_tex_adj_v2") == 0 ||
            strcmp(var->key, "pcsx_rearmed_neon_enhancement_tex_adj") == 0) {
            var->value = textureFixupEnabled.load(std::memory_order_relaxed) ? "enabled" : "disabled";
            return true;
        }
        // Desactivar explícitamente el Speed Hack: puede causar defectos gráficos.
        if (strcmp(var->key, "pcsx_rearmed_neon_enhancement_no_main") == 0) {
            var->value = "disabled";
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
                rgb32OutputEnabled ? "enabled" : "disabled";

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

    if (
        !data ||
        !emulatorWindow ||
        width == 0 ||
        height == 0
    ) {
        return;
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

                    dstRow[x] =
                        0xFF000000 |
                        (((p & 0x1F) * 255 / 31) << 16) |
                        ((((p >> 5) & 0x1F) * 255 / 31) << 8) |
                        (((p >> 10) & 0x1F) * 255 / 31);
                }
            }
        }

        if (fxaaEnabled.load(std::memory_order_relaxed)) {
            applyFxaa(dst, copyW, copyH, buffer.stride);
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

// ---------------------------------------------------------
// JNI: FXAA SOFTWARE
// ---------------------------------------------------------

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setFxaaEnabled(
    JNIEnv*, jobject, jboolean enabled
) {
    fxaaEnabled.store(enabled == JNI_TRUE, std::memory_order_relaxed);
}

// ---------------------------------------------------------
// JNI: RGB32 OUTPUT
// ---------------------------------------------------------

extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setRGB32Output(
    JNIEnv*,
    jobject,
    jboolean enabled
) {

    rgb32OutputEnabled = (enabled == JNI_TRUE);

    // Notificar al core que hay una opción modificada.
    // El cambio se aplicará al volver a cargar el juego.
    varUpdated = true;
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

    audioResetQueue();
    neonEnhancementAvailable.store(false);
    analogModeApplied.store(false, std::memory_order_release);
    isRunning = true;

    if (!initOpenSL()) {
        lastStatusMsg = "Error al iniciar audio";
        shutdownOpenSL();
        isRunning = false;
        { std::lock_guard<std::mutex> lock(windowMutex); if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }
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

        lastStatusMsg = "Error motor";
        isRunning = false;

        shutdownOpenSL();
        { std::lock_guard<std::mutex> lock(windowMutex); if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }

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
        { std::lock_guard<std::mutex> lock(windowMutex); if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }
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
            retro_run();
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
                                if (out && std::rename(tempPath.c_str(), path.c_str()) == 0)
                                    lastStatusMsg = "Estado guardado correctamente";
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
                        if (in && retro_unserialize(state.data(), state.size()))
                            lastStatusMsg = "Estado cargado correctamente";
                        else lastStatusMsg = "El archivo de estado no es compatible";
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
    { std::lock_guard<std::mutex> lock(windowMutex); if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }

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
