#include <jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <cstring>
#include <cstdint>
#include <string>
#include <atomic>
#include <mutex>
#include <thread>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <algorithm>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "XperiaEmuCore", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "XperiaEmuCore", __VA_ARGS__)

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

struct retro_log_callback {
    void (*log)(unsigned level, const char *fmt, ...);
};

typedef bool (*retro_environment_t)(unsigned cmd, void *data);
typedef void (*retro_video_refresh_t)(const void *data, unsigned width, unsigned height, size_t pitch);
typedef void (*retro_audio_sample_t)(int16_t left, int16_t right);
typedef size_t (*retro_audio_sample_batch_t)(const int16_t *data, size_t frames);
typedef void (*retro_input_poll_t)(void);
typedef int16_t (*retro_input_state_t)(unsigned port, unsigned device, unsigned index, unsigned id);

static ANativeWindow* emulatorWindow = nullptr;
static std::mutex windowMutex;
static std::atomic<bool> isRunning(false);
static int16_t joypadState[16] = {0};
static int16_t analogState[2][2] = {{0, 0}, {0, 0}};
static unsigned pixelFormat = 0;
static unsigned lastW = 0;
static unsigned lastH = 0;
static std::string gSaveDir = "/data/local/tmp";
static std::string lastStatusMsg = "Iniciando...";

static void core_log(unsigned, const char *fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    LOGI("[CORE] %s", buf);
}

static bool core_environment(unsigned cmd, void *data) {
    unsigned baseCmd = cmd & ~0x10000;
    switch (baseCmd) {
        case 3:
            if (data) *static_cast<bool*>(data) = true;
            return true;
        case 9:
        case 31:
        case 32:
            if (data) *static_cast<const char**>(data) = gSaveDir.c_str();
            return true;
        case 10:
            if (data) pixelFormat = *static_cast<unsigned*>(data);
            return true;
        case 15:
            if (data) {
                auto* var = static_cast<retro_variable*>(data);
                if (var->key && strcmp(var->key, "pcsx_rearmed_drc") == 0) {
                    var->value = "disabled"; // Modo intérprete ultra-estable sin cierres de memoria
                    return true;
                }
                var->value = nullptr;
            }
            return false;
        case 16:
            return true;
        case 17:
            if (data) *static_cast<bool*>(data) = false;
            return true;
        case 24:
            if (data) *static_cast<uint64_t*>(data) = (1 << 1) | (1 << 5);
            return true;
        case 27:
            if (data) {
                auto* cb = static_cast<retro_log_callback*>(data);
                cb->log = core_log;
            }
            return true;
        default:
            return false;
    }
}

static void core_video_refresh(const void *data, unsigned width, unsigned height, size_t pitch) {
    std::lock_guard<std::mutex> lock(windowMutex);
    if (!data || !emulatorWindow || width == 0 || height == 0) return;

    if (width != lastW || height != lastH) {
        ANativeWindow_setBuffersGeometry(emulatorWindow, width, height, WINDOW_FORMAT_RGBA_8888);
        lastW = width;
        lastH = height;
    }

    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(emulatorWindow, &buffer, nullptr) == 0) {
        uint32_t* dst = static_cast<uint32_t*>(buffer.bits);
        const uint8_t* srcRow = static_cast<const uint8_t*>(data);
        unsigned copyW = std::min(width, static_cast<unsigned>(buffer.width));
        unsigned copyH = std::min(height, static_cast<unsigned>(buffer.height));

        if (pixelFormat == 2) { // RGB565
            for (unsigned y = 0; y < copyH; y++) {
                const uint16_t* src = reinterpret_cast<const uint16_t*>(srcRow + y * pitch);
                uint32_t* dstRow = dst + y * buffer.stride;
                for (unsigned x = 0; x < copyW; x++) {
                    uint16_t p = src[x];
                    uint8_t r = ((p >> 11) & 0x1F) * 255 / 31;
                    uint8_t g = ((p >> 5) & 0x3F) * 255 / 63;
                    uint8_t b = (p & 0x1F) * 255 / 31;
                    dstRow[x] = 0xFF000000 | (b << 16) | (g << 8) | r;
                }
            }
        } else if (pixelFormat == 1) { // XRGB8888
            for (unsigned y = 0; y < copyH; y++) {
                const uint32_t* src = reinterpret_cast<const uint32_t*>(srcRow + y * pitch);
                uint32_t* dstRow = dst + y * buffer.stride;
                for (unsigned x = 0; x < copyW; x++) {
                    uint32_t p = src[x];
                    uint8_t r = (p >> 16) & 0xFF;
                    uint8_t g = (p >> 8) & 0xFF;
                    uint8_t b = p & 0xFF;
                    dstRow[x] = 0xFF000000 | (b << 16) | (g << 8) | r;
                }
            }
        } else { // 0RGB1555
            for (unsigned y = 0; y < copyH; y++) {
                const uint16_t* src = reinterpret_cast<const uint16_t*>(srcRow + y * pitch);
                uint32_t* dstRow = dst + y * buffer.stride;
                for (unsigned x = 0; x < copyW; x++) {
                    uint16_t p = src[x];
                    uint8_t r = ((p >> 10) & 0x1F) * 255 / 31;
                    uint8_t g = ((p >> 5) & 0x1F) * 255 / 31;
                    uint8_t b = (p & 0x1F) * 255 / 31;
                    dstRow[x] = 0xFF000000 | (b << 16) | (g << 8) | r;
                }
            }
        }
        ANativeWindow_unlockAndPost(emulatorWindow);
    }
}

static void core_audio_sample(int16_t, int16_t) {}
static size_t core_audio_sample_batch(const int16_t*, size_t frames) { return frames; }
static void core_input_poll(void) {}

static int16_t core_input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (port != 0) return 0;
    if (device == 1 && id < 16) return joypadState[id];
    if (device == 5 && index < 2 && id < 2) return analogState[index][id];
    return 0;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_getCoreStatus(JNIEnv* env, jobject) {
    return env->NewStringUTF(lastStatusMsg.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_startEmulatorCore(
        JNIEnv* env, jobject, jobject surface, jstring romPath, jstring coreLibPath, jstring saveDir) {

    const char* rom = env->GetStringUTFChars(romPath, nullptr);
    const char* corePath = env->GetStringUTFChars(coreLibPath, nullptr);
    const char* sDir = env->GetStringUTFChars(saveDir, nullptr);
    gSaveDir = sDir;

    {
        std::lock_guard<std::mutex> lock(windowMutex);
        emulatorWindow = ANativeWindow_fromSurface(env, surface);
        lastW = 0;
        lastH = 0;
    }
    isRunning = true;

    void* handle = dlopen(corePath, RTLD_LAZY);
    if (!handle) {
        const char* err = dlerror();
        lastStatusMsg = std::string("Error motor: ") + (err ? err : "desconocido");
        env->ReleaseStringUTFChars(romPath, rom);
        env->ReleaseStringUTFChars(coreLibPath, corePath);
        env->ReleaseStringUTFChars(saveDir, sDir);
        return;
    }

    auto retro_init = (void (*)(void))dlsym(handle, "retro_init");
    auto retro_deinit = (void (*)(void))dlsym(handle, "retro_deinit");
    auto retro_set_environment = (void (*)(retro_environment_t))dlsym(handle, "retro_set_environment");
    auto retro_set_video_refresh = (void (*)(retro_video_refresh_t))dlsym(handle, "retro_set_video_refresh");
    auto retro_set_audio_sample = (void (*)(retro_audio_sample_t))dlsym(handle, "retro_set_audio_sample");
    auto retro_set_audio_sample_batch = (void (*)(retro_audio_sample_batch_t))dlsym(handle, "retro_set_audio_sample_batch");
    auto retro_set_input_poll = (void (*)(retro_input_poll_t))dlsym(handle, "retro_set_input_poll");
    auto retro_set_input_state = (void (*)(retro_input_state_t))dlsym(handle, "retro_set_input_state");
    auto retro_load_game = (bool (*)(const struct retro_game_info*))dlsym(handle, "retro_load_game");
    auto retro_run = (void (*)(void))dlsym(handle, "retro_run");
    auto retro_set_controller_port_device = (void (*)(unsigned, unsigned))dlsym(handle, "retro_set_controller_port_device");

    retro_set_environment(core_environment);
    retro_set_video_refresh(core_video_refresh);
    retro_set_audio_sample(core_audio_sample);
    retro_set_audio_sample_batch(core_audio_sample_batch);
    retro_set_input_poll(core_input_poll);
    retro_set_input_state(core_input_state);

    retro_init();
    if (retro_set_controller_port_device) {
        retro_set_controller_port_device(0, 1);
    }

    struct retro_game_info gameInfo = { rom, nullptr, 0, nullptr };
    if (retro_load_game && retro_load_game(&gameInfo)) {
        lastStatusMsg = "OK: Juego ejecutándose";
        while (isRunning) {
            auto frameStart = std::chrono::steady_clock::now();
            retro_run();
            auto elapsed = std::chrono::steady_clock::now() - frameStart;
            auto target = std::chrono::microseconds(16666);
            if (elapsed < target) {
                std::this_thread::sleep_for(target - elapsed);
            }
        }
    } else {
        lastStatusMsg = std::string("Archivo rechazado: ") + rom;
    }

    if (retro_deinit) retro_deinit();
    dlclose(handle);
    env->ReleaseStringUTFChars(romPath, rom);
    env->ReleaseStringUTFChars(coreLibPath, corePath);
    env->ReleaseStringUTFChars(saveDir, sDir);
}

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendKeyEvent(JNIEnv*, jobject, jint keyCode, jboolean isPressed) {
if (keyCode >= 0 && keyCode < 16) joypadState[keyCode] = isPressed ? 1 : 0;
}
extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendTouchpadEvent(
JNIEnv*, jobject, jint padId, jfloat x, jfloat y, jboolean isTouching) {
if (padId >= 0 && padId < 2) {
analogState[padId][0] = isTouching ? static_cast<int16_t>(x * 32767.0f) : 0;
analogState[padId][1] = isTouching ? static_cast<int16_t>(y * 32767.0f) : 0;
}
}
extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendScreenTouch(
JNIEnv*, jobject, jfloat, jfloat, jint) {}
extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_stopEmulatorCore(JNIEnv*, jobject) {
isRunning = false;
std::lock_guard<std::mutex> lock(windowMutex);
if (emulatorWindow != nullptr) {
ANativeWindow_release(emulatorWindow);
emulatorWindow = nullptr;
}
}
