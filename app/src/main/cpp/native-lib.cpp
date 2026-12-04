
#include <jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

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
static EGLDisplay eglDisplay = EGL_NO_DISPLAY;
static EGLSurface eglSurface = EGL_NO_SURFACE;
static EGLContext eglContext = EGL_NO_CONTEXT;
static GLuint glProgram = 0;
static GLuint glTexture = 0;
static std::mutex shaderPathMutex;
static std::string requestedShaderPath;
static std::string activeShaderPath;
static std::atomic<bool> controllerChangePending{true};

static std::atomic<bool> isRunning(false);
static std::atomic<bool> analogModeEnabled(true);
static std::atomic<bool> activeAnalogMode(true);
static std::atomic<bool> analogModeApplied(false);
static std::atomic<bool> rgb32OutputEnabled(false);
static std::atomic<bool> neonEnhancementEnabled(false);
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



static GLuint compileGlShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static GLuint buildGlProgram(const std::string& fragmentSource) {
    const char* vertexSource =
        "attribute vec2 aPosition; attribute vec2 aTexCoord; varying vec2 vTexCoord;"
        "void main(){ gl_Position=vec4(aPosition,0.0,1.0); vTexCoord=aTexCoord; }";
    GLuint vs = compileGlShader(GL_VERTEX_SHADER, vertexSource);
    GLuint fs = compileGlShader(GL_FRAGMENT_SHADER, fragmentSource.c_str());
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glBindAttribLocation(program, 0, "aPosition");
    glBindAttribLocation(program, 1, "aTexCoord");
    glLinkProgram(program);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    glDeleteShader(vs);
    glDeleteShader(fs);
    if (!linked) {
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

static const std::string defaultFragmentShader =
    "precision mediump float; uniform sampler2D uTexture; varying vec2 vTexCoord;"
    "void main(){ gl_FragColor=texture2D(uTexture,vTexCoord); }";

static bool initGlRenderer(ANativeWindow* window) {
    eglDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (eglDisplay == EGL_NO_DISPLAY) return false;
    EGLint major = 0, minor = 0;
    if (!eglInitialize(eglDisplay, &major, &minor)) return false;
    const EGLint attrs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig config = nullptr;
    EGLint count = 0;
    if (!eglChooseConfig(eglDisplay, attrs, &config, 1, &count) || count == 0) return false;
    const EGLint contextAttrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    eglContext = eglCreateContext(eglDisplay, config, EGL_NO_CONTEXT, contextAttrs);
    if (eglContext == EGL_NO_CONTEXT) return false;
    eglSurface = eglCreateWindowSurface(eglDisplay, config, window, nullptr);
    if (eglSurface == EGL_NO_SURFACE) return false;
    if (!eglMakeCurrent(eglDisplay, eglSurface, eglSurface, eglContext)) return false;
    glProgram = buildGlProgram(defaultFragmentShader);
    if (!glProgram) return false;
    glGenTextures(1, &glTexture);
    glBindTexture(GL_TEXTURE_2D, glTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

static void updateExternalShaderIfNeeded() {
    std::string path;
    {
        std::lock_guard<std::mutex> lock(shaderPathMutex);
        path = requestedShaderPath;
    }
    if (path == activeShaderPath) return;
    GLuint nextProgram = 0;
    if (!path.empty()) {
        std::ifstream in(path, std::ios::binary);
        if (in) {
            std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (source.find("precision ") == std::string::npos) {
                if (source.rfind("#version 100", 0) == 0) {
                    const size_t lineEnd = source.find('\n');
                    if (lineEnd != std::string::npos)
                        source.insert(lineEnd + 1, "precision mediump float;\n");
                } else {
                    source = "precision mediump float;\n" + source;
                }
            }
            if (source.find("void main") != std::string::npos &&
                source.find("gl_FragColor") != std::string::npos &&
                source.find("uTexture") != std::string::npos &&
                source.find("vTexCoord") != std::string::npos) {
                nextProgram = buildGlProgram(source);
            }
        }
    } else {
        nextProgram = buildGlProgram(defaultFragmentShader);
    }
    if (nextProgram) {
        if (glProgram) glDeleteProgram(glProgram);
        glProgram = nextProgram;
        activeShaderPath = path;
        lastStatusMsg = path.empty() ? "Shader desactivado" : "Shader GLSL aplicado";
    } else {
        lastStatusMsg = "Error al cargar shader GLSL; se conserva el shader anterior";
    }
}

static void destroyGlRenderer() {
    if (eglDisplay != EGL_NO_DISPLAY && eglContext != EGL_NO_CONTEXT) {
        eglMakeCurrent(eglDisplay, eglSurface, eglSurface, eglContext);
        if (glTexture) glDeleteTextures(1, &glTexture);
        if (glProgram) glDeleteProgram(glProgram);
    }
    glTexture = 0;
    glProgram = 0;
    if (eglDisplay != EGL_NO_DISPLAY) {
        eglMakeCurrent(eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (eglSurface != EGL_NO_SURFACE) eglDestroySurface(eglDisplay, eglSurface);
        if (eglContext != EGL_NO_CONTEXT) eglDestroyContext(eglDisplay, eglContext);
        eglTerminate(eglDisplay);
    }
    eglDisplay = EGL_NO_DISPLAY;
    eglSurface = EGL_NO_SURFACE;
    eglContext = EGL_NO_CONTEXT;
}

// ---------------------------------------------------------
// VIDEO
// ---------------------------------------------------------

static void core_video_refresh(
    const void *data, unsigned width, unsigned height, size_t pitch
) {
    if (!data || !width || !height || eglDisplay == EGL_NO_DISPLAY ||
        eglSurface == EGL_NO_SURFACE || !eglMakeCurrent(eglDisplay, eglSurface, eglSurface, eglContext))
        return;

    updateExternalShaderIfNeeded();
    EGLint surfaceW = 0, surfaceH = 0;
    eglQuerySurface(eglDisplay, eglSurface, EGL_WIDTH, &surfaceW);
    eglQuerySurface(eglDisplay, eglSurface, EGL_HEIGHT, &surfaceH);
    if (surfaceW <= 0 || surfaceH <= 0) return;

    std::vector<uint8_t> rgba(static_cast<size_t>(width) * height * 4);
    for (unsigned y = 0; y < height; ++y) {
        const uint8_t* row = static_cast<const uint8_t*>(data) + y * pitch;
        for (unsigned x = 0; x < width; ++x) {
            uint8_t* dst = &rgba[(static_cast<size_t>(y) * width + x) * 4];
            if (pixelFormat == 1) {
                uint32_t p = reinterpret_cast<const uint32_t*>(row)[x];
                dst[0] = static_cast<uint8_t>(p & 0xFF);
                dst[1] = static_cast<uint8_t>((p >> 8) & 0xFF);
                dst[2] = static_cast<uint8_t>((p >> 16) & 0xFF);
            } else if (pixelFormat == 2) {
                uint16_t p = reinterpret_cast<const uint16_t*>(row)[x];
                dst[0] = static_cast<uint8_t>((p & 0x1F) * 255 / 31);
                dst[1] = static_cast<uint8_t>(((p >> 5) & 0x3F) * 255 / 63);
                dst[2] = static_cast<uint8_t>(((p >> 11) & 0x1F) * 255 / 31);
            } else {
                uint16_t p = reinterpret_cast<const uint16_t*>(row)[x];
                dst[0] = static_cast<uint8_t>((p & 0x1F) * 255 / 31);
                dst[1] = static_cast<uint8_t>(((p >> 5) & 0x1F) * 255 / 31);
                dst[2] = static_cast<uint8_t>(((p >> 10) & 0x1F) * 255 / 31);
            }
            dst[3] = 255;
        }
    }

    glViewport(0, 0, surfaceW, surfaceH);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, glTexture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, static_cast<GLsizei>(width),
                 static_cast<GLsizei>(height), 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());

    const GLfloat vertices[] = {
        -1.f,-1.f, 0.f,1.f,  1.f,-1.f, 1.f,1.f,
        -1.f, 1.f, 0.f,0.f,  1.f, 1.f, 1.f,0.f
    };
    glUseProgram(glProgram);
    glUniform1i(glGetUniformLocation(glProgram, "uTexture"), 0);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), vertices);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), vertices + 2);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    eglSwapBuffers(eglDisplay, eglSurface);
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



extern "C"
JNIEXPORT void JNICALL
Java_com_tuempresa_xperiaplayemu_MainActivity_setExternalShader(
    JNIEnv* env, jobject, jstring path
) {
    std::string value;
    if (path) {
        const char* chars = env->GetStringUTFChars(path, nullptr);
        if (chars) {
            value = chars;
            env->ReleaseStringUTFChars(path, chars);
        }
    }
    std::lock_guard<std::mutex> lock(shaderPathMutex);
    requestedShaderPath = value;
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
    jstring saveDir
) {

    setpriority(PRIO_PROCESS, 0, -16);

    const char* rom =
        env->GetStringUTFChars(romPath, nullptr);

    const char* corePath =
        env->GetStringUTFChars(coreLibPath, nullptr);

    const char* sDir =
        env->GetStringUTFChars(saveDir, nullptr);

    gSaveDir = sDir;

    {
        std::lock_guard<std::mutex> lock(windowMutex);

        emulatorWindow =
            ANativeWindow_fromSurface(env, surface);

        lastW = 0;
        lastH = 0;
    }

    audioResetQueue();
    if (!initGlRenderer(emulatorWindow)) {
        lastStatusMsg = "Error al iniciar OpenGL ES 2.0";
        isRunning = false;
        destroyGlRenderer();
        if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; }
        env->ReleaseStringUTFChars(romPath, rom);
        env->ReleaseStringUTFChars(coreLibPath, corePath);
        env->ReleaseStringUTFChars(saveDir, sDir);
        return;
    }
    activeShaderPath = "__renderer_reinitialized__";
    neonEnhancementAvailable.store(false);
    analogModeApplied.store(false, std::memory_order_release);
    isRunning = true;

    if (!initOpenSL()) {
        lastStatusMsg = "Error al iniciar audio";
        shutdownOpenSL();
        isRunning = false;
        destroyGlRenderer();
        { std::lock_guard<std::mutex> lock(windowMutex); if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }
        env->ReleaseStringUTFChars(romPath, rom);
        env->ReleaseStringUTFChars(coreLibPath, corePath);
        env->ReleaseStringUTFChars(saveDir, sDir);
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
        destroyGlRenderer();
        { std::lock_guard<std::mutex> lock(windowMutex); if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }

        env->ReleaseStringUTFChars(romPath, rom);
        env->ReleaseStringUTFChars(coreLibPath, corePath);
        env->ReleaseStringUTFChars(saveDir, sDir);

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
        destroyGlRenderer();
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

        lastStatusMsg = "OK: Juego ejecutándose";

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
            if (command == 1 || command == 2) {
                std::string path;
                {
                    std::lock_guard<std::mutex> lock(statePathMutex);
                    path = pendingStatePath;
                }
                const size_t stateSize = retro_serialize_size ? retro_serialize_size() : 0;
                if (command == 1) {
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
    destroyGlRenderer();
    { std::lock_guard<std::mutex> lock(windowMutex); if (emulatorWindow) { ANativeWindow_release(emulatorWindow); emulatorWindow = nullptr; } }

    if (retro_deinit) {
        retro_deinit();
    }

    dlclose(handle);

    shutdownOpenSL();

    env->ReleaseStringUTFChars(romPath, rom);
    env->ReleaseStringUTFChars(coreLibPath, corePath);
    env->ReleaseStringUTFChars(saveDir, sDir);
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
    JNIEnv*,
    jobject
) {

    isRunning = false;
}
