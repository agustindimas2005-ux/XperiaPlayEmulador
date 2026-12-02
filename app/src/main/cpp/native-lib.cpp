#include <jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <cstring>
#include <cstdint>
#include <string>
#include <atomic>
#include <thread>
#include <chrono>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "XperiaEmuCore", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "XperiaEmuCore", __VA_ARGS__)

struct retro_game_info {
    const char *path;
    const void *data;
    size_t size;
    const char *meta;
};

typedef bool (*retro_environment_t)(unsigned cmd, void *data);
typedef void (*retro_video_refresh_t)(const void *data, unsigned width, unsigned height, size_t pitch);
typedef void (*retro_audio_sample_t)(int16_t left, int16_t right);
typedef size_t (*retro_audio_sample_batch_t)(const int16_t *data, size_t frames);
typedef void (*retro_input_poll_t)(void);
typedef int16_t (*retro_input_state_t)(unsigned port, unsigned device, unsigned index, unsigned id);

static ANativeWindow* emulatorWindow = nullptr;
static std::atomic<bool> isRunning(false);
static int16_t joypadState[16] = {0};
static int16_t analogState[2][2] = {{0, 0}, {0, 0}};
static unsigned pixelFormat = 0;
static std::string gSaveDir = "/data/local/tmp";

static bool core_environment(unsigned cmd, void *data) {
    switch (cmd) {
        case 10: // RETRO_ENVIRONMENT_SET_PIXEL_FORMAT
            pixelFormat = *static_cast<unsigned*>(data);
            return true;
        case 3:  // RETRO_ENVIRONMENT_GET_CAN_DUPE
            *static_cast<bool*>(data) = true;
            return true;
        case 9:  // RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY
        case 31: // RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY
            *static_cast<const char**>(data) = gSaveDir.c_str();
            return true;
        default:
            return false;
    }
}

static void core_video_refresh(const void *data, unsigned width, unsigned height, size_t pitch) {
    if (!data || !emulatorWindow) return;

    ANativeWindow_setBuffersGeometry(emulatorWindow, width, height, WINDOW_FORMAT_RGBA_8888);
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(emulatorWindow, &buffer, nullptr) == 0) {
        uint32_t* dst = static_cast<uint32_t*>(buffer.bits);
        const uint8_t* srcRow = static_cast<const uint8_t*>(data);

        if (pixelFormat == 2) { // RGB565
            for (unsigned y = 0; y < height; y++) {
                const uint16_t* src = reinterpret_cast<const uint16_t*>(srcRow + y * pitch);
                uint32_t* dstRow = dst + y * buffer.stride;
                for (unsigned x = 0; x < width; x++) {
                    uint16_t p = src[x];
                    uint8_t r = ((p >> 11) & 0x1F) * 255 / 31;
                    uint8_t g = ((p >> 5) & 0x3F) * 255 / 63;
                    uint8_t b = (p & 0x1F) * 255 / 31;
                    dstRow[x] = 0xFF000000 | (b << 16) | (g << 8) | r;
                }
            }
        } else if (pixelFormat == 1) { // XRGB8888
            for (unsigned y = 0; y < height; y++) {
                const uint32_t* src = reinterpret_cast<const uint32_t*>(srcRow + y * pitch);
                uint32_t* dstRow = dst + y * buffer.stride;
                for (unsigned x = 0; x < width; x++) {
                    uint32_t p = src[x];
                    uint8_t r = (p >> 16) & 0xFF;
                    uint8_t g = (p >> 8) & 0xFF;
                    uint8_t b = p & 0xFF;
                    dstRow[x] = 0xFF000000 | (b << 16) | (g << 8) | r;
                }
            }
        } else { // 0RGB1555 (Formato por defecto al iniciar Libretro)
            for (unsigned y = 0; y < height; y++) {
                const uint16_t* src = reinterpret_cast<const uint16_t*>(srcRow + y * pitch);
                uint32_t* dstRow = dst + y * buffer.stride;
                for (unsigned x = 0; x < width; x++) {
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

static void drawFallbackBlueScreen() {
    if (!emulatorWindow) return;
    ANativeWindow_setBuffersGeometry(emulatorWindow, 854, 480, WINDOW_FORMAT_RGBA_8888);
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(emulatorWindow, &buffer, nullptr) == 0) {
        uint32_t* pixels = static_cast<uint32_t*>(buffer.bits);
        for (int i = 0; i < buffer.width * buffer.height; i++) pixels[i] = 0xFF883300;
        ANativeWindow_unlockAndPost(emulatorWindow);
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_startEmulatorCore(
        JNIEnv* env, jobject, jobject surface, jstring romPath, jstring coreLibPath, jstring saveDir) {

    const char* rom = env->GetStringUTFChars(romPath, nullptr);
    const char* corePath = env->GetStringUTFChars(coreLibPath, nullptr);
    const char* sDir = env->GetStringUTFChars(saveDir, nullptr);
    gSaveDir = sDir;
    emulatorWindow = ANativeWindow_fromSurface(env, surface);
    isRunning = true;

    void* handle = dlopen(corePath, RTLD_LAZY);
    if (!handle || strlen(rom) == 0) {
        LOGE("Sin ROM o núcleo no cargado: %s", dlerror());
        drawFallbackBlueScreen();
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
        retro_set_controller_port_device(0, 5);
    }

    struct retro_game_info gameInfo = { rom, nullptr, 0, nullptr };
    if (retro_load_game && retro_load_game(&gameInfo)) {
        LOGI("Juego cargado: %s", rom);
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
        LOGE("Fallo al abrir juego: %s", rom);
        drawFallbackBlueScreen();
    }

    if (retro_deinit) retro_deinit();
    dlclose(handle);
    env->ReleaseStringUTFChars(romPath, rom);
    env->ReleaseStringUTFChars(coreLibPath, corePath);
    env->ReleaseStringUTFChars(saveDir, sDir);
}

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendKeyEvent(
        JNIEnv*, jobject, jint keyCode, jboolean isPressed) {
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
    if (emulatorWindow != nullptr) {
        ANativeWindow_release(emulatorWindow);
        emulatorWindow = nullptr;
    }
}
