#pragma once
// OpenGL without a screen, for the tests (EGL_PLATFORM=surfaceless)
#include <EGL/egl.h>
inline bool egl(int w, int h) {
    const EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(d, nullptr, nullptr);
    const EGLint want[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
    EGLConfig c;
    EGLint n = 0;
    if (!eglChooseConfig(d, want, &c, 1, &n) || !n) return false;
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint v[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE}, s[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
    const auto x = eglCreateContext(d, c, EGL_NO_CONTEXT, v);
    const auto f = eglCreatePbufferSurface(d, c, s);
    return eglMakeCurrent(d, f, f, x);
}
