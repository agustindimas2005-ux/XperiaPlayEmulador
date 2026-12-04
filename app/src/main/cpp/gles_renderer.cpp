#include "gles_renderer.h"

#include <android/log.h>
#include <algorithm>
#include <cstring>

#define LOG_TAG "XperiaGLES"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT 0x80E1
#endif

GlesRenderer gGlesRenderer;

static const char* VERTEX_SHADER = R"(
attribute vec2 aPosition;
attribute vec2 aTexCoord;
varying vec2 vTexCoord;
void main() {
    gl_Position = vec4(aPosition, 0.0, 1.0);
    vTexCoord = aTexCoord;
}
)";

static const char* FRAGMENT_SHADER = R"(
precision mediump float;
uniform sampler2D uTexture;
uniform vec2 uInverseSize;
uniform int uShaderFlags;
varying vec2 vTexCoord;

float luma(vec3 rgb) {
    return dot(rgb, vec3(0.299, 0.587, 0.114));
}
bool flagEnabled(float bitValue) {
    return mod(floor(float(uShaderFlags) / bitValue), 2.0) > 0.5;
}

vec2 warpCoord(vec2 uv) {
    if (flagEnabled(8.0)) {
        vec2 p = uv * 2.0 - 1.0;
        p *= 1.0 + 0.075 * dot(p, p);
        uv = p * 0.5 + 0.5;
    }
    return uv;
}
vec3 sampleScene(vec2 uv) {
    vec2 p = warpCoord(uv);
    if (flagEnabled(8.0) && (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0)) return vec3(0.0);
    return texture2D(uTexture, p).rgb;
}
void main() {
    vec3 center = sampleScene(vTexCoord);
    vec3 resultColor = center;
    if (flagEnabled(1.0)) {

    vec2 px = uInverseSize;
    vec3 nw = sampleScene(vTexCoord + vec2(-px.x, -px.y));
    vec3 ne = sampleScene(vTexCoord + vec2( px.x, -px.y));
    vec3 sw = sampleScene(vTexCoord + vec2(-px.x,  px.y));
    vec3 se = sampleScene(vTexCoord + vec2( px.x,  px.y));

    float lumaM = luma(center);
    float lumaNW = luma(nw);
    float lumaNE = luma(ne);
    float lumaSW = luma(sw);
    float lumaSE = luma(se);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    float range = lumaMax - lumaMin;

    if (range < max(0.0312, lumaMax * 0.125)) {
        resultColor = center;
    } else {

    vec2 direction;
    direction.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    direction.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));

    float reduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.03125, 0.0078125);
    float reciprocal = 1.0 / (min(abs(direction.x), abs(direction.y)) + reduce);
    direction = clamp(direction * reciprocal, vec2(-8.0), vec2(8.0)) * px;

    vec3 rgbA = 0.5 * (
        sampleScene(vTexCoord + direction * (1.0 / 3.0 - 0.5)) +
        sampleScene(vTexCoord + direction * (2.0 / 3.0 - 0.5))
    );

    vec3 rgbB = rgbA * 0.5 + 0.25 * (
        sampleScene(vTexCoord + direction * -0.5) +
        sampleScene(vTexCoord + direction *  0.5)
    );

    float lumaB = luma(rgbB);
    resultColor = (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
    }
    }
    if (flagEnabled(2.0)) {
        float scan = 0.92 + 0.08 * sin(gl_FragCoord.y * 3.14159265);
        resultColor *= scan;
    }
    if (flagEnabled(4.0)) {
        float stripe = mod(floor(gl_FragCoord.x), 3.0);
        vec3 mask = stripe < 1.0 ? vec3(1.0, 0.88, 0.88) : (stripe < 2.0 ? vec3(0.88, 1.0, 0.88) : vec3(0.88, 0.88, 1.0));
        resultColor *= mask;
    }
    gl_FragColor = vec4(resultColor, 1.0);
}
)";

static GLuint compileShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    if (!shader) return 0;
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        if (length > 1) {
            char* log = new char[static_cast<size_t>(length)];
            glGetShaderInfoLog(shader, length, nullptr, log);
            LOGE("Shader compile error: %s", log);
            delete[] log;
        }
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool GlesRenderer::createProgram() {
    GLuint vs = compileShader(GL_VERTEX_SHADER, VERTEX_SHADER);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, FRAGMENT_SHADER);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glBindAttribLocation(program_, 0, "aPosition");
    glBindAttribLocation(program_, 1, "aTexCoord");
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = GL_FALSE;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLint length = 0;
        glGetProgramiv(program_, GL_INFO_LOG_LENGTH, &length);
        if (length > 1) {
            char* log = new char[static_cast<size_t>(length)];
            glGetProgramInfoLog(program_, length, nullptr, log);
            LOGE("Program link error: %s", log);
            delete[] log;
        }
        glDeleteProgram(program_);
        program_ = 0;
        return false;
    }

    positionLoc_ = glGetAttribLocation(program_, "aPosition");
    texCoordLoc_ = glGetAttribLocation(program_, "aTexCoord");
    samplerLoc_ = glGetUniformLocation(program_, "uTexture");
    shaderFlagsLoc_ = glGetUniformLocation(program_, "uShaderFlags");
    inverseSizeLoc_ = glGetUniformLocation(program_, "uInverseSize");
    return positionLoc_ >= 0 && texCoordLoc_ >= 0 && samplerLoc_ >= 0 &&
           shaderFlagsLoc_ >= 0 && inverseSizeLoc_ >= 0;
}

bool GlesRenderer::init(ANativeWindow* window) {
    if (!window) return false;

    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display_ == EGL_NO_DISPLAY) return false;

    EGLint major = 0, minor = 0;
    if (eglInitialize(display_, &major, &minor) != EGL_TRUE) {
        shutdown();
        return false;
    }

    const EGLint configAttrs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig config = nullptr;
    EGLint count = 0;
    if (eglChooseConfig(display_, configAttrs, &config, 1, &count) != EGL_TRUE || count < 1) {
        shutdown();
        return false;
    }

    // Asegurar que el formato de buffers de la Surface coincide con el EGLConfig.
    EGLint nativeVisualId = 0;
    if (eglGetConfigAttrib(display_, config, EGL_NATIVE_VISUAL_ID, &nativeVisualId) != EGL_TRUE ||
        ANativeWindow_setBuffersGeometry(window, 0, 0, nativeVisualId) != 0) {
        shutdown();
        return false;
    }

    const EGLint contextAttrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, contextAttrs);
    if (context_ == EGL_NO_CONTEXT) {
        shutdown();
        return false;
    }

    surface_ = eglCreateWindowSurface(display_, config, window, nullptr);
    if (surface_ == EGL_NO_SURFACE) {
        shutdown();
        return false;
    }

    if (eglMakeCurrent(display_, surface_, surface_, context_) != EGL_TRUE) {
        shutdown();
        return false;
    }

    const char* glExtensions = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    bgraUploadSupported_ = glExtensions &&
        std::strstr(glExtensions, "GL_EXT_texture_format_BGRA8888") != nullptr;

    if (!createProgram()) {
        shutdown();
        return false;
    }

    glGenTextures(1, &texture_);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    eglQuerySurface(display_, surface_, EGL_WIDTH, &surfaceWidth_);
    eglQuerySurface(display_, surface_, EGL_HEIGHT, &surfaceHeight_);
    if (glGetError() != GL_NO_ERROR) {
        shutdown();
        return false;
    }
    return true;
}

bool GlesRenderer::convertFrame(const void* data, unsigned width, unsigned height,
                                size_t pitch, unsigned pixelFormat) {
    if (!data || !width || !height) return false;
    const size_t needed = static_cast<size_t>(width) * height * 4;
    if (rgba_.size() != needed) rgba_.resize(needed);

    const auto* bytes = static_cast<const uint8_t*>(data);
    for (unsigned y = 0; y < height; ++y) {
        uint8_t* out = rgba_.data() + static_cast<size_t>(y) * width * 4;
        if (pixelFormat == 1) {
            const auto* row = reinterpret_cast<const uint32_t*>(bytes + static_cast<size_t>(y) * pitch);
            for (unsigned x = 0; x < width; ++x) {
                const uint32_t p = row[x];
                // Libretro XRGB8888 llega como 0x00RRGGBB.
                out[x*4+0] = static_cast<uint8_t>((p >> 16) & 255);
                out[x*4+1] = static_cast<uint8_t>((p >> 8) & 255);
                out[x*4+2] = static_cast<uint8_t>(p & 255);
                out[x*4+3] = 255;
            }
        } else {
            const auto* row = reinterpret_cast<const uint16_t*>(bytes + static_cast<size_t>(y) * pitch);
            for (unsigned x = 0; x < width; ++x) {
                const uint16_t p = row[x];
                if (pixelFormat == 2) {
                    // RGB565: los 5 bits menos significativos representan rojo.
                    out[x*4+0] = static_cast<uint8_t>((p & 31) * 255 / 31);
                    out[x*4+1] = static_cast<uint8_t>(((p >> 5) & 63) * 255 / 63);
                    out[x*4+2] = static_cast<uint8_t>(((p >> 11) & 31) * 255 / 31);
                } else {
                    out[x*4+0] = static_cast<uint8_t>((p & 31) * 255 / 31);
                    out[x*4+1] = static_cast<uint8_t>(((p >> 5) & 31) * 255 / 31);
                    out[x*4+2] = static_cast<uint8_t>(((p >> 10) & 31) * 255 / 31);
                }
                out[x*4+3] = 255;
            }
        }
    }
    return true;
}

bool GlesRenderer::render(const void* data, unsigned width, unsigned height, size_t pitch,
                          unsigned pixelFormat, unsigned shaderFlags) {
    if (display_ == EGL_NO_DISPLAY || surface_ == EGL_NO_SURFACE ||
        context_ == EGL_NO_CONTEXT || !data) return false;
    if (eglGetCurrentContext() != context_ &&
        eglMakeCurrent(display_, surface_, surface_, context_) != EGL_TRUE) return false;

    // Cuando el core entrega XRGB8888 y la GPU admite BGRA, subir el buffer
    // directamente evita convertir cada píxel en la CPU y copiarlo a rgba_.
    // Si la extensión o el pitch no coinciden, conservar la ruta compatible.
    const bool directBgra = pixelFormat == 1 && bgraUploadSupported_ &&
                            pitch == static_cast<size_t>(width) * 4;
    if (!directBgra && !convertFrame(data, width, height, pitch, pixelFormat))
        return false;

    const GLenum uploadFormat = directBgra ? GL_BGRA_EXT : GL_RGBA;
    const GLenum internalFormat = directBgra ? GL_BGRA_EXT : GL_RGBA;
    const void* uploadData = directBgra ? data : static_cast<const void*>(rgba_.data());

    glBindTexture(GL_TEXTURE_2D, texture_);
    if (textureWidth_ != width || textureHeight_ != height) {
        glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internalFormat),
                     static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                     0, uploadFormat, GL_UNSIGNED_BYTE, uploadData);
        textureWidth_ = width;
        textureHeight_ = height;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(width),
                        static_cast<GLsizei>(height), uploadFormat, GL_UNSIGNED_BYTE, uploadData);
    }

    eglQuerySurface(display_, surface_, EGL_WIDTH, &surfaceWidth_);
    eglQuerySurface(display_, surface_, EGL_HEIGHT, &surfaceHeight_);
    if (surfaceWidth_ <= 0 || surfaceHeight_ <= 0) return false;

    glViewport(0, 0, surfaceWidth_, surfaceHeight_);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    const float sourceAspect = static_cast<float>(width) / static_cast<float>(height);
    const float targetAspect = static_cast<float>(surfaceWidth_) / static_cast<float>(surfaceHeight_);
    float halfW = 1.0f, halfH = 1.0f;
    if (targetAspect > sourceAspect) halfW = sourceAspect / targetAspect;
    else halfH = targetAspect / sourceAspect;

    const GLfloat vertices[] = {
        -halfW, -halfH, 0.0f, 1.0f,
         halfW, -halfH, 1.0f, 1.0f,
        -halfW,  halfH, 0.0f, 0.0f,
         halfW,  halfH, 1.0f, 0.0f
    };

    glUseProgram(program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glUniform1i(samplerLoc_, 0);
    glUniform1i(shaderFlagsLoc_, static_cast<GLint>(shaderFlags));
    glUniform2f(inverseSizeLoc_, 1.0f / static_cast<float>(width),
                1.0f / static_cast<float>(height));

    glEnableVertexAttribArray(static_cast<GLuint>(positionLoc_));
    glEnableVertexAttribArray(static_cast<GLuint>(texCoordLoc_));
    glVertexAttribPointer(static_cast<GLuint>(positionLoc_), 2, GL_FLOAT, GL_FALSE,
                          4 * sizeof(GLfloat), vertices);
    glVertexAttribPointer(static_cast<GLuint>(texCoordLoc_), 2, GL_FLOAT, GL_FALSE,
                          4 * sizeof(GLfloat), vertices + 2);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(static_cast<GLuint>(positionLoc_));
    glDisableVertexAttribArray(static_cast<GLuint>(texCoordLoc_));

    return eglSwapBuffers(display_, surface_) == EGL_TRUE;
}

void GlesRenderer::shutdown() {
    if (display_ != EGL_NO_DISPLAY) {
        if (context_ != EGL_NO_CONTEXT && surface_ != EGL_NO_SURFACE)
            eglMakeCurrent(display_, surface_, surface_, context_);
        if (texture_) glDeleteTextures(1, &texture_);
        if (program_) glDeleteProgram(program_);
        if (context_ != EGL_NO_CONTEXT) {
            eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroyContext(display_, context_);
        }
        if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
        eglTerminate(display_);
    }
    display_ = EGL_NO_DISPLAY;
    surface_ = EGL_NO_SURFACE;
    context_ = EGL_NO_CONTEXT;
    program_ = 0;
    texture_ = 0;
    textureWidth_ = textureHeight_ = 0;
    surfaceWidth_ = surfaceHeight_ = 0;
    rgba_.clear();
    bgraUploadSupported_ = false;
}
