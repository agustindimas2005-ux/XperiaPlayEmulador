#include <jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "XperiaEmuCore", __VA_ARGS__)

static ANativeWindow* emulatorWindow = nullptr;

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_startEmulatorCore(
        JNIEnv* env, jobject, jobject surface, jstring romPath) {
    const char* path = env->GetStringUTFChars(romPath, nullptr);
    emulatorWindow = ANativeWindow_fromSurface(env, surface);
    LOGI("Iniciando motor con imagen en: %s", path);
    if (emulatorWindow != nullptr) {
        ANativeWindow_setBuffersGeometry(emulatorWindow, 854, 480, WINDOW_FORMAT_RGBA_8888);
        ANativeWindow_Buffer buffer;
        if (ANativeWindow_lock(emulatorWindow, &buffer, nullptr) == 0) {
            uint32_t* pixels = static_cast<uint32_t*>(buffer.bits);
            for (int i = 0; i < buffer.width * buffer.height; i++) pixels[i] = 0xFF883300;
            ANativeWindow_unlockAndPost(emulatorWindow);
        }
    }
    env->ReleaseStringUTFChars(romPath, path);
}

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendKeyEvent(
        JNIEnv*, jobject, jint keyCode, jboolean isPressed) {
    LOGI("Boton fisico: %d | Estado: %d", keyCode, isPressed);
}

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendTouchpadEvent(
        JNIEnv*, jobject, jint padId, jfloat x, jfloat y, jboolean isTouching) {
    LOGI("Touchpad %d -> X: %.2f, Y: %.2f | Activo: %d", padId, x, y, isTouching);
}

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_sendScreenTouch(
        JNIEnv*, jobject, jfloat x, jfloat y, jint action) {
    LOGI("Toque pantalla (854x480) -> X: %.1f, Y: %.1f | Accion: %d", x, y, action);
}

extern "C" JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_stopEmulatorCore(JNIEnv*, jobject) {
    if (emulatorWindow != nullptr) {
        ANativeWindow_release(emulatorWindow);
        emulatorWindow = nullptr;
    }
}
