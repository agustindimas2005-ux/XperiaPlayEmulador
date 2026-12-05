#pragma once

#include <android/native_window.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <cstdint>
#include <cstddef>
#include <vector>

class GlesRenderer {
public:
    bool init(ANativeWindow* window);
    bool render(const void* data, unsigned width, unsigned height, size_t pitch,
                unsigned pixelFormat, unsigned shaderFlags, unsigned aspectMode);
    bool redraw(unsigned shaderFlags, unsigned aspectMode);
    bool presentHardwareFrame();
    void shutdown();

private:
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLSurface surface_ = EGL_NO_SURFACE;
    EGLContext context_ = EGL_NO_CONTEXT;
    GLuint program_ = 0;
    GLuint texture_ = 0;
    GLint positionLoc_ = -1;
    GLint texCoordLoc_ = -1;
    GLint samplerLoc_ = -1;
    GLint shaderFlagsLoc_ = -1;
    GLint inverseSizeLoc_ = -1;
    bool bgraUploadSupported_ = false;
    bool hasFrame_ = false;
    unsigned textureWidth_ = 0;
    unsigned textureHeight_ = 0;
    int surfaceWidth_ = 0;
    int surfaceHeight_ = 0;
    std::vector<uint8_t> rgba_;

    bool drawCached(unsigned shaderFlags, unsigned aspectMode);
    bool createProgram();
    bool convertFrame(const void* data, unsigned width, unsigned height,
                      size_t pitch, unsigned pixelFormat);
};

extern GlesRenderer gGlesRenderer;
