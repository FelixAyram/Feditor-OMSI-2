#pragma once
// The drawing thread of the phone: its OpenGL context lives as long as the app, the window comes and goes.
#include "app/app.hpp"

#include <EGL/egl.h>
#include <android/native_window.h>
#include <condition_variable>
#include <thread>

namespace feditor {
class Screen {
public:
    explicit Screen(App& app);
    ~Screen();
    void window(ANativeWindow* w); // null: gone; comes back once nobody draws on it
    void touch(Touch t);           // in the screen's pixels

private:
    void run();
    bool context();
    bool take(ANativeWindow* w);
    void wake();
    App& app_;
    std::mutex mu_;
    std::condition_variable cv_;
    ANativeWindow* want_ = nullptr;
    bool changed_ = false, stop_ = false, woken_ = false;
    std::atomic<float> share_{1.f};
    EGLDisplay d_ = EGL_NO_DISPLAY;
    EGLConfig c_ = nullptr;
    EGLContext x_ = EGL_NO_CONTEXT;
    EGLSurface none_ = EGL_NO_SURFACE, s_ = EGL_NO_SURFACE;
    std::thread t_;
};
} // namespace feditor
