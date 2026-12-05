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
precision highp float;
uniform sampler2D uTexture;
uniform vec2 uInverseSize;
uniform vec2 uTextureScale;
uniform int uShaderFlags;
varying vec2 vTexCoord;
float luma(vec3 c) { return dot(c, vec3(0.299,0.587,0.114)); }
bool flagEnabled(float b) { return mod(floor(float(uShaderFlags)/b),2.0)>0.5; }
vec2 warpCoord(vec2 uv) {
    if (flagEnabled(8.0)||flagEnabled(32.0)||flagEnabled(64.0)||flagEnabled(2048.0)) {
        vec2 p=uv*2.0-1.0;
        float amount=flagEnabled(8.0)?0.010:0.006;
        p*=1.0+amount*dot(p,p); uv=p*0.5+0.5;
    }
    return uv;
}
vec3 sampleScene(vec2 uv) {
    vec2 p=warpCoord(uv);
    if ((flagEnabled(8.0)||flagEnabled(32.0)||flagEnabled(64.0)||flagEnabled(2048.0)) &&
        (p.x<0.0||p.x>1.0||p.y<0.0||p.y>1.0)) return vec3(0.0);
    return texture2D(uTexture,p*uTextureScale).rgb;
}
void main() {
    vec3 color=sampleScene(vTexCoord);
    if (flagEnabled(1.0)) {
        vec2 px=uInverseSize;
        vec3 nw=sampleScene(vTexCoord+vec2(-px.x,-px.y));
        vec3 ne=sampleScene(vTexCoord+vec2(px.x,-px.y));
        vec3 sw=sampleScene(vTexCoord+vec2(-px.x,px.y));
        vec3 se=sampleScene(vTexCoord+vec2(px.x,px.y));
        float m=luma(color);
        float mn=min(m,min(min(luma(nw),luma(ne)),min(luma(sw),luma(se))));
        float mx=max(m,max(max(luma(nw),luma(ne)),max(luma(sw),luma(se))));
        if (mx-mn>=max(0.0312,mx*0.125)) {
            vec2 d;
            d.x=-((luma(nw)+luma(ne))-(luma(sw)+luma(se)));
            d.y=((luma(nw)+luma(sw))-(luma(ne)+luma(se)));
            float reduce=max((luma(nw)+luma(ne)+luma(sw)+luma(se))*0.03125,0.0078125);
            d=clamp(d/(min(abs(d.x),abs(d.y))+reduce),vec2(-8.0),vec2(8.0))*px;
            vec3 a=0.5*(sampleScene(vTexCoord+d*(1.0/3.0-0.5))+sampleScene(vTexCoord+d*(2.0/3.0-0.5)));
            vec3 b=a*0.5+0.25*(sampleScene(vTexCoord+d*-0.5)+sampleScene(vTexCoord+d*0.5));
            float lb=luma(b); color=(lb<mn||lb>mx)?a:b;
        }
    }
    if (flagEnabled(128.0)) {
        vec2 px=uInverseSize*1.15;
        vec3 blur=(sampleScene(vTexCoord+vec2(px.x,0.0))+sampleScene(vTexCoord-vec2(px.x,0.0))+
                   sampleScene(vTexCoord+vec2(0.0,px.y))+sampleScene(vTexCoord-vec2(0.0,px.y)))*0.25;
        color=clamp(color+(color-blur)*0.32,0.0,1.0);
    }
    if (flagEnabled(256.0)) {
        float y=luma(color); color=clamp(vec3(y)+(color-vec3(y))*1.28,0.0,1.0);
    }
    if (flagEnabled(2.0)) {
        float sourceLine = floor(vTexCoord.y / uInverseSize.y);
        float scan = mod(sourceLine, 2.0) < 1.0 ? 0.84 : 1.0;
        color *= scan;
    }
    if (flagEnabled(4.0)) {
        float s=mod(floor(gl_FragCoord.x),3.0);
        vec3 mask=s<1.0?vec3(1.0,0.78,0.78):(s<2.0?vec3(0.78,1.0,0.78):vec3(0.78,0.78,1.0));
        color*=mask;
    }
    if (flagEnabled(16.0)) {
        float s=mod(floor(gl_FragCoord.x),3.0);
        vec3 mask=s<1.0?vec3(1.0,0.84,0.84):(s<2.0?vec3(0.84,1.0,0.84):vec3(0.84,0.84,1.0));
        color*=mask*(0.90+0.10*cos(gl_FragCoord.y*3.14159265));
    }
    if (flagEnabled(32.0)) {
        float s=mod(floor(gl_FragCoord.x),3.0);
        vec3 mask=s<1.0?vec3(1.08,0.91,0.88):(s<2.0?vec3(0.92,1.02,0.88):vec3(0.88,0.93,1.08));
        color*=mask*vec3(1.025,1.005,0.975);
    }
    if (flagEnabled(64.0)) {
        float s=mod(floor(gl_FragCoord.x),3.0);
        vec3 mask=s<1.0?vec3(1.06,0.90,0.90):(s<2.0?vec3(0.90,1.04,0.96):vec3(0.90,0.96,1.10));
        color*=mask*vec3(0.97,1.005,1.035);
    }
    if (flagEnabled(1024.0)) {
        float scan=0.88+0.12*(0.5+0.5*cos(gl_FragCoord.y*3.14159265));
        color*=scan*vec3(1.015,1.01,1.0);
    }
    if (flagEnabled(2048.0)) {
        float s=mod(floor(gl_FragCoord.x),3.0);
        vec3 mask=s<1.0?vec3(1.0,0.86,0.86):(s<2.0?vec3(0.86,1.0,0.86):vec3(0.86,0.86,1.0));
        color*=mask*vec3(1.015,1.0,0.985);
    }
    if (flagEnabled(512.0)) {
        float haze=0.34;
        float depth=0.94+0.06*smoothstep(0.0,1.0,vTexCoord.y);
        color=mix(color,vec3(0.57,0.62,0.60),haze*depth);
        color=clamp((color-vec3(0.5))*0.82+vec3(0.5),0.0,1.0);
    }

    // XVEE original: realce de detalle local, monocromático para no alterar
    // el balance RGB. Solo actúa donde existe contraste de borde.
    if (flagEnabled(4096.0) || flagEnabled(8192.0)) {
        vec2 px = uInverseSize;
        vec3 n = sampleScene(vTexCoord + vec2(0.0, -px.y));
        vec3 s = sampleScene(vTexCoord + vec2(0.0,  px.y));
        vec3 e = sampleScene(vTexCoord + vec2( px.x, 0.0));
        vec3 w = sampleScene(vTexCoord + vec2(-px.x, 0.0));
        vec3 localAvg = (n + s + e + w) * 0.25;
        float edge = max(max(abs(luma(color)-luma(n)), abs(luma(color)-luma(s))),
                         max(abs(luma(color)-luma(e)), abs(luma(color)-luma(w))));
        float strength = flagEnabled(4096.0) ? 0.42 : 0.27;
        float gate = flagEnabled(4096.0)
            ? smoothstep(0.018, 0.145, edge)
            : smoothstep(0.030, 0.190, edge);
        float detail = (luma(color) - luma(localAvg)) * strength * gate;
        color = clamp(color + vec3(detail), 0.0, 1.0);
    }
    gl_FragColor=vec4(clamp(color,0.0,1.0),1.0);
}
)";

// The Libretro OpenGL core and our presentation pass share one GLES context.
// Preserve every state touched by the frontend pass so SwanStation's GL state
// cache remains valid when control returns from retro_video_refresh().
class ScopedGLState {
public:
    ScopedGLState() {
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer_);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer_);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture_);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture0_);
        glActiveTexture(static_cast<GLenum>(activeTexture_));
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray_);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer_);
        glGetIntegerv(GL_VIEWPORT, viewport_);
        glGetIntegerv(GL_SCISSOR_BOX, scissorBox_);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor_);
        glGetBooleanv(GL_COLOR_WRITEMASK, colorMask_);
        blend_ = glIsEnabled(GL_BLEND);
        depthTest_ = glIsEnabled(GL_DEPTH_TEST);
        stencilTest_ = glIsEnabled(GL_STENCIL_TEST);
        scissorTest_ = glIsEnabled(GL_SCISSOR_TEST);
        cullFace_ = glIsEnabled(GL_CULL_FACE);
    }

    ~ScopedGLState() {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFramebuffer_));
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(readFramebuffer_));
        glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
        glScissor(scissorBox_[0], scissorBox_[1], scissorBox_[2], scissorBox_[3]);
        glClearColor(clearColor_[0], clearColor_[1], clearColor_[2], clearColor_[3]);
        glColorMask(colorMask_[0], colorMask_[1], colorMask_[2], colorMask_[3]);
        setEnabled(GL_BLEND, blend_);
        setEnabled(GL_DEPTH_TEST, depthTest_);
        setEnabled(GL_STENCIL_TEST, stencilTest_);
        setEnabled(GL_SCISSOR_TEST, scissorTest_);
        setEnabled(GL_CULL_FACE, cullFace_);
        glUseProgram(static_cast<GLuint>(program_));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture0_));
        glActiveTexture(static_cast<GLenum>(activeTexture_));
        glBindVertexArray(static_cast<GLuint>(vertexArray_));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(arrayBuffer_));
    }

    ScopedGLState(const ScopedGLState&) = delete;
    ScopedGLState& operator=(const ScopedGLState&) = delete;

private:
    static void setEnabled(GLenum capability, GLboolean enabled) {
        if (enabled) glEnable(capability);
        else glDisable(capability);
    }

    GLint drawFramebuffer_ = 0;
    GLint readFramebuffer_ = 0;
    GLint program_ = 0;
    GLint activeTexture_ = GL_TEXTURE0;
    GLint texture0_ = 0;
    GLint vertexArray_ = 0;
    GLint arrayBuffer_ = 0;
    GLint viewport_[4] = {};
    GLint scissorBox_[4] = {};
    GLfloat clearColor_[4] = {};
    GLboolean colorMask_[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    GLboolean blend_ = GL_FALSE;
    GLboolean depthTest_ = GL_FALSE;
    GLboolean stencilTest_ = GL_FALSE;
    GLboolean scissorTest_ = GL_FALSE;
    GLboolean cullFace_ = GL_FALSE;
};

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
    textureScaleLoc_ = glGetUniformLocation(program_, "uTextureScale");
    return positionLoc_ >= 0 && texCoordLoc_ >= 0 && samplerLoc_ >= 0 &&
           shaderFlagsLoc_ >= 0 && inverseSizeLoc_ >= 0 && textureScaleLoc_ >= 0;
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
        EGL_RENDERABLE_TYPE, 0x0040, // EGL_OPENGL_ES3_BIT_KHR
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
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

    const EGLint contextAttrs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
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

    glGenVertexArrays(1, &vertexArray_);
    glBindVertexArray(vertexArray_);
    glGenBuffers(1, &vertexBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER, 4 * 4 * sizeof(GLfloat), nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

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
                    // Libretro RGB565: RRRRRGGGGGGBBBBB (rojo en los 5 bits altos).
                    out[x*4+0] = static_cast<uint8_t>(((p >> 11) & 31) * 255 / 31);
                    out[x*4+1] = static_cast<uint8_t>(((p >> 5) & 63) * 255 / 63);
                    out[x*4+2] = static_cast<uint8_t>((p & 31) * 255 / 31);
                } else {
                    // Libretro 0RGB1555: el canal rojo también ocupa los bits altos.
                    out[x*4+0] = static_cast<uint8_t>(((p >> 10) & 31) * 255 / 31);
                    out[x*4+1] = static_cast<uint8_t>(((p >> 5) & 31) * 255 / 31);
                    out[x*4+2] = static_cast<uint8_t>((p & 31) * 255 / 31);
                }
                out[x*4+3] = 255;
            }
        }
    }
    return true;
}

bool GlesRenderer::render(const void* data, unsigned width, unsigned height, size_t pitch,
                          unsigned pixelFormat, unsigned shaderFlags, unsigned aspectMode) {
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
    // The software-renderer path has no hardware FBO allocation to compare
    // against. Only enforce the bound when a hardware target exists.
    if (hwFramebuffer_ &&
        (width > hwFramebufferWidth_ || height > hwFramebufferHeight_))
        return false;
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

    hasFrame_ = true;
    hasHardwareFrame_ = false;
    return drawCached(shaderFlags, aspectMode);
}

GLuint GlesRenderer::hardwareFramebuffer(int scale) {
    if (display_ == EGL_NO_DISPLAY || surface_ == EGL_NO_SURFACE || context_ == EGL_NO_CONTEXT)
        return 0;
    if (eglGetCurrentContext() != context_ &&
        eglMakeCurrent(display_, surface_, surface_, context_) != EGL_TRUE)
        return 0;

    scale = std::clamp(scale, 1, 5);
    const unsigned wantedWidth = 1024u * static_cast<unsigned>(scale);
    const unsigned wantedHeight = 512u * static_cast<unsigned>(scale);
    if (hwFramebuffer_ && hwFramebufferScale_ == static_cast<unsigned>(scale))
        return hwFramebuffer_;

    // The previous hardware frame is no longer valid once its target is resized.
    hasHardwareFrame_ = false;
    if (hwFramebuffer_) {
        glDeleteFramebuffers(1, &hwFramebuffer_);
        glDeleteTextures(1, &hwColorTexture_);
        glDeleteRenderbuffers(1, &hwDepthStencil_);
        hwFramebuffer_ = hwColorTexture_ = hwDepthStencil_ = 0;
    }
    hwFramebufferWidth_ = hwFramebufferHeight_ = hwFramebufferScale_ = 0;

    glGenFramebuffers(1, &hwFramebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, hwFramebuffer_);
    glGenTextures(1, &hwColorTexture_);
    glBindTexture(GL_TEXTURE_2D, hwColorTexture_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, wantedWidth, wantedHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hwColorTexture_, 0);

    glGenRenderbuffers(1, &hwDepthStencil_);
    glBindRenderbuffer(GL_RENDERBUFFER, hwDepthStencil_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, wantedWidth, wantedHeight);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, hwDepthStencil_);

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE || glGetError() != GL_NO_ERROR) {
        LOGE("Libretro hardware FBO incomplete: 0x%x (%ux%u)", status, wantedWidth, wantedHeight);
        glDeleteFramebuffers(1, &hwFramebuffer_);
        glDeleteTextures(1, &hwColorTexture_);
        glDeleteRenderbuffers(1, &hwDepthStencil_);
        hwFramebuffer_ = hwColorTexture_ = hwDepthStencil_ = 0;
        hwFramebufferWidth_ = hwFramebufferHeight_ = hwFramebufferScale_ = 0;
        return 0;
    }
    hwFramebufferWidth_ = wantedWidth;
    hwFramebufferHeight_ = wantedHeight;
    hwFramebufferScale_ = static_cast<unsigned>(scale);
    return hwFramebuffer_;
}

bool GlesRenderer::presentHardwareFrame(unsigned width, unsigned height,
                                        unsigned shaderFlags, unsigned aspectMode) {
    if (display_ == EGL_NO_DISPLAY || surface_ == EGL_NO_SURFACE || context_ == EGL_NO_CONTEXT || !width || !height)
        return false;
    if (eglGetCurrentContext() != context_ &&
        eglMakeCurrent(display_, surface_, surface_, context_) != EGL_TRUE)
        return false;

    // Keep the core's GL state intact across our post-processing and swap.
    // SwanStation calls this frontend callback from its own GL render path.
    ScopedGLState restoreCoreState;

    if (!hwFramebuffer_ || !hwColorTexture_ ||
        width > hwFramebufferWidth_ || height > hwFramebufferHeight_) {
        LOGE("Invalid SwanStation frame %ux%u for hardware FBO %ux%u",
             width, height, hwFramebufferWidth_, hwFramebufferHeight_);
        return false;
    }

    // The core's color attachment is already a sampleable GLES texture.
    // Sample it directly instead of copying the entire frame into texture_ on
    // every refresh. This removes a full-resolution GPU copy per frame.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    flipTextureY_ = false; // Hardware FBO uses OpenGL's bottom-left origin.
    const bool presented = drawCached(shaderFlags, aspectMode, hwColorTexture_, width, height);
    flipTextureY_ = true;
    if (presented) {
        hasFrame_ = true;
        hasHardwareFrame_ = true;
        hardwareFrameWidth_ = width;
        hardwareFrameHeight_ = height;
    }
    return presented;
}

bool GlesRenderer::redraw(unsigned shaderFlags, unsigned aspectMode) {
    if (!hasFrame_ || display_ == EGL_NO_DISPLAY || surface_ == EGL_NO_SURFACE || context_ == EGL_NO_CONTEXT) return false;
    if (eglGetCurrentContext() != context_ && eglMakeCurrent(display_, surface_, surface_, context_) != EGL_TRUE) return false;
    ScopedGLState restoreState;
    if (hasHardwareFrame_ && hwColorTexture_ && hardwareFrameWidth_ && hardwareFrameHeight_) {
        flipTextureY_ = false;
        const bool presented = drawCached(shaderFlags, aspectMode, hwColorTexture_,
                                           hardwareFrameWidth_, hardwareFrameHeight_);
        flipTextureY_ = true;
        return presented;
    }
    if (texture_ == 0) return false;
    return drawCached(shaderFlags, aspectMode);
}

bool GlesRenderer::drawCached(unsigned shaderFlags, unsigned aspectMode,
                              GLuint sourceTexture, unsigned sourceWidth, unsigned sourceHeight) {
    eglQuerySurface(display_, surface_, EGL_WIDTH, &surfaceWidth_);
    eglQuerySurface(display_, surface_, EGL_HEIGHT, &surfaceHeight_);
    if (surfaceWidth_ <= 0 || surfaceHeight_ <= 0) return false;

    glViewport(0, 0, surfaceWidth_, surfaceHeight_);
    // This pass is a full-screen composite, independent of the PS1 core's
    // blend/depth/scissor state. The caller restores the previous GL state.
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    const float targetAspect = static_cast<float>(surfaceWidth_) / static_cast<float>(surfaceHeight_);
    const float sourceAspect = aspectMode == 0 ? (4.0f / 3.0f) : (aspectMode == 1 ? (16.0f / 9.0f) : targetAspect);
    float halfW = 1.0f, halfH = 1.0f;
    if (aspectMode != 2) {
        if (targetAspect > sourceAspect) halfW = sourceAspect / targetAspect;
        else halfH = targetAspect / sourceAspect;
    }

    const GLfloat bottomTexY = flipTextureY_ ? 1.0f : 0.0f;
    const GLfloat topTexY = flipTextureY_ ? 0.0f : 1.0f;
    const GLfloat vertices[] = {
        -halfW, -halfH, 0.0f, bottomTexY,
         halfW, -halfH, 1.0f, bottomTexY,
        -halfW,  halfH, 0.0f, topTexY,
         halfW,  halfH, 1.0f, topTexY
    };

    const GLuint inputTexture = sourceTexture ? sourceTexture : texture_;
    const unsigned inputWidth = sourceTexture ? sourceWidth : textureWidth_;
    const unsigned inputHeight = sourceTexture ? sourceHeight : textureHeight_;
    if (!inputTexture || !inputWidth || !inputHeight) return false;

    glUseProgram(program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, inputTexture);
    glUniform1i(samplerLoc_, 0);
    glUniform1i(shaderFlagsLoc_, static_cast<GLint>(shaderFlags));
    glUniform2f(inverseSizeLoc_, 1.0f / static_cast<float>(inputWidth),
                1.0f / static_cast<float>(inputHeight));
    // Sample the centre of the final active texel instead of the exact
    // active-region boundary. With GL_LINEAR, sampling at width/FBO-width
    // blends the last game pixel with unused FBO padding and can create a
    // one-pixel coloured seam on the right/bottom edges against black.
    const float textureScaleX = sourceTexture && hwFramebufferWidth_
        ? (static_cast<float>(inputWidth) - 0.5f) / static_cast<float>(hwFramebufferWidth_) : 1.0f;
    const float textureScaleY = sourceTexture && hwFramebufferHeight_
        ? (static_cast<float>(inputHeight) - 0.5f) / static_cast<float>(hwFramebufferHeight_) : 1.0f;
    glUniform2f(textureScaleLoc_, textureScaleX, textureScaleY);

    glBindVertexArray(vertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);
    glEnableVertexAttribArray(static_cast<GLuint>(positionLoc_));
    glEnableVertexAttribArray(static_cast<GLuint>(texCoordLoc_));
    glVertexAttribPointer(static_cast<GLuint>(positionLoc_), 2, GL_FLOAT, GL_FALSE,
                          4 * sizeof(GLfloat), reinterpret_cast<const void*>(0));
    glVertexAttribPointer(static_cast<GLuint>(texCoordLoc_), 2, GL_FLOAT, GL_FALSE,
                          4 * sizeof(GLfloat), reinterpret_cast<const void*>(2 * sizeof(GLfloat)));
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(static_cast<GLuint>(positionLoc_));
    glDisableVertexAttribArray(static_cast<GLuint>(texCoordLoc_));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    return eglSwapBuffers(display_, surface_) == EGL_TRUE;

}

void GlesRenderer::shutdown() {
    if (display_ != EGL_NO_DISPLAY) {
        if (context_ != EGL_NO_CONTEXT && surface_ != EGL_NO_SURFACE)
            eglMakeCurrent(display_, surface_, surface_, context_);
        if (hwFramebuffer_) glDeleteFramebuffers(1, &hwFramebuffer_);
        if (hwColorTexture_) glDeleteTextures(1, &hwColorTexture_);
        if (hwDepthStencil_) glDeleteRenderbuffers(1, &hwDepthStencil_);
        if (vertexBuffer_) glDeleteBuffers(1, &vertexBuffer_);
        if (vertexArray_) glDeleteVertexArrays(1, &vertexArray_);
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
    vertexArray_ = vertexBuffer_ = 0;
    hwFramebuffer_ = hwColorTexture_ = hwDepthStencil_ = 0;
    hwFramebufferWidth_ = hwFramebufferHeight_ = hwFramebufferScale_ = 0;
    textureWidth_ = textureHeight_ = 0;
    hasFrame_ = false;
    hasHardwareFrame_ = false;
    hardwareFrameWidth_ = hardwareFrameHeight_ = 0;
    surfaceWidth_ = surfaceHeight_ = 0;
    rgba_.clear();
    bgraUploadSupported_ = false;
}
