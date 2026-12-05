#pragma once

#include <android/native_window.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <cstdint>
#include <cstddef>
#include <vector>

class GlesRenderer {
public:
    bool init(ANativeWindow* window);
    bool render(const void* data, unsigned width, unsigned height, size_t pitch,
                unsigned pixelFormat, unsigned shaderFlags, unsigned aspectMode);
    bool redraw(unsigned shaderFlags, unsigned aspectMode);
    GLuint hardwareFramebuffer(int scale);
    bool presentHardwareFrame(unsigned width, unsigned height, unsigned shaderFlags, unsigned aspectMode);
    void shutdown();

private:
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLSurface surface_ = EGL_NO_SURFACE;
    EGLContext context_ = EGL_NO_CONTEXT;
    GLuint program_ = 0;
    GLuint texture_ = 0;
    GLuint vertexArray_ = 0;
    GLuint vertexBuffer_ = 0;
    GLuint hwFramebuffer_ = 0;
    GLuint hwColorTexture_ = 0;
    GLuint hwDepthStencil_ = 0;
    unsigned hwFramebufferWidth_ = 0;
    unsigned hwFramebufferHeight_ = 0;
    unsigned hwFramebufferScale_ = 0;
    GLint positionLoc_ = -1;
    GLint texCoordLoc_ = -1;
    GLint samplerLoc_ = -1;
    GLint shaderFlagsLoc_ = -1;
    GLint inverseSizeLoc_ = -1;
    GLint textureScaleLoc_ = -1;
    bool bgraUploadSupported_ = false;
    bool flipTextureY_ = true;
    bool hasFrame_ = false;
    bool hasHardwareFrame_ = false;
    unsigned hardwareFrameWidth_ = 0;
    unsigned hardwareFrameHeight_ = 0;
    unsigned textureWidth_ = 0;
    unsigned textureHeight_ = 0;
    int surfaceWidth_ = 0;
    int surfaceHeight_ = 0;
    std::vector<uint8_t> rgba_;

    bool drawCached(unsigned shaderFlags, unsigned aspectMode,
                    GLuint sourceTexture = 0, unsigned sourceWidth = 0, unsigned sourceHeight = 0);
    bool createProgram();
    bool convertFrame(const void* data, unsigned width, unsigned height,
                      size_t pitch, unsigned pixelFormat);
};

extern GlesRenderer gGlesRenderer;
